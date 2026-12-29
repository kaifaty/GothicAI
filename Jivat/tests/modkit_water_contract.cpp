// Water in Mod Kit contract test (`gothic-modkit-water-contract` / `check-modkit-water`):
//   Zero Gothic II external assets required. Covers:
//   1. DynamicWorld / CollisionWorld / WaterVolumes physics:
//      - waterRay dry -> flooded transition, covered chamber vs lower dry tunnel ceiling check, sphere bounds
//      - waterVelocityAt combining body + source + sink flow vectors, radial fallback, disabled ports
//      - viscosity = 1.0 baseline vs viscosity = 6.0 increased drag on dynamic wood boxes
//      - sleeping dry dynamic body wake-up when WaterVolumes rises + downstream (+z) sweep
//   2. Default recovery vs persistent overrides across HeadlessWorldAdapter::advanceWorldSim & DynamicWorld::tick
//   3. Save/Load & world transitions (HeadlessWorldAdapter + Serialize/SaveArchive::Current == 65):
//      - World A transient vs persistent + cross-world persistent mutation on B + cross-world reset tombstone
//        across A -> B -> A and Save/Load, plus legacy archive compatibility
//   4. Validation errors (data/worlds.json & patches/*.json) reporting BOTH file path and exact field path
//   5. Luau API (query.water_at/body/source/sink, tx:*_water_*), read-only hook blocking + fault counting,
//      out-of-range domain reject without fault, and atomic multi-op rollback
//   6. Real GameSession + World + MoveAlgo calm-water viscosity + Save/Load persistence
//   7. Example package `mods/examples/sluice_gate_demo` end-to-end execution via ModHost + HeadlessWorldAdapter

#include "commandline.h"
#include "game/gamerules.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "gothic.h"
#include "graphics/bounds.h"
#include "modkit/contentregistry.h"
#include "modkit/modhooks.h"
#include "modkit/modhost.h"
#include "modkit/modtransaction.h"
#include "modkit/worldadapter.h"
#include "physics/collisionworld.h"
#include "physics/dynamicworld.h"
#include "physics/watervolumes.h"
#include "resources.h"
#include "savearchive.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "worldchunks.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>
#include <Tempest/Pixmap>

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

int gFailures = 0;

void checkImpl(bool cond, const char* expr, int line) {
  if(!cond) {
    std::fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, line, expr);
    ++gFailures;
    }
  }

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __LINE__)

void writeTextFile(const fs::path& p, std::string_view text) {
  if(p.has_parent_path())
    fs::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  if(!out) {
    std::fprintf(stderr, "Failed to write %s\n", p.string().c_str());
    std::exit(2);
    }
  out.write(text.data(), std::streamsize(text.size()));
  }

Tempest::Matrix4x4 translateCm(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

double getStateNumber(const modkit::ModStateStore& st, std::string_view modId, std::string_view key) {
  const auto v = st.get(modId, key);
  if(!v.has_value())
    return std::numeric_limits<double>::quiet_NaN();
  if(const auto* dv = std::get_if<double>(&*v))
    return *dv;
  if(const auto* iv = std::get_if<int64_t>(&*v))
    return double(*iv);
  return std::numeric_limits<double>::quiet_NaN();
  }

asset::WorldMesh makeFlatFloorMesh(float floorYCm, float halfSpanCm, std::string_view name = "WATER_FLOOR.ZEN") {
  asset::WorldMesh mesh;
  mesh.name = std::string(name);

  asset::Material stone{};
  stone.name              = "FLOOR_STONE";
  stone.group             = asset::MaterialGroup::STONE;
  stone.color             = asset::Color{110, 110, 110, 255};
  stone.texture           = "DEFAULT.TGA";
  stone.disable_collision = false;
  mesh.materials.push_back(stone);

  constexpr int   N    = 8;
  const float     step = (2.f * halfSpanCm) / float(N);
  const uint32_t  stride = uint32_t(N + 1);
  mesh.vertices.reserve(size_t(stride) * size_t(stride));
  mesh.features.reserve(size_t(stride) * size_t(stride));

  for(int iz = 0; iz <= N; ++iz) {
    for(int ix = 0; ix <= N; ++ix) {
      const float x = -halfSpanCm + float(ix) * step;
      const float z = -halfSpanCm + float(iz) * step;
      mesh.vertices.push_back(asset::Vec3{x, floorYCm, z});
      asset::VertexFeature f{};
      f.texture = asset::Vec2{float(ix) / float(N), float(iz) / float(N)};
      f.light   = 0xFFFFFFFFu;
      f.normal  = asset::Vec3{0.f, 1.f, 0.f};
      mesh.features.push_back(f);
      }
    }
  mesh.bbox = asset::Aabb{
    asset::Vec3{-halfSpanCm, floorYCm - 10.f, -halfSpanCm},
    asset::Vec3{ halfSpanCm, floorYCm + 10.f,  halfSpanCm}
    };

  for(int iz = 0; iz < N; ++iz) {
    for(int ix = 0; ix < N; ++ix) {
      const uint32_t v00 = uint32_t(iz) * stride + uint32_t(ix);
      const uint32_t v10 = v00 + 1u;
      const uint32_t v01 = v00 + stride;
      const uint32_t v11 = v01 + 1u;
      auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.polygons.vertex_indices.push_back(a);
        mesh.polygons.vertex_indices.push_back(b);
        mesh.polygons.vertex_indices.push_back(c);
        mesh.polygons.feature_indices.push_back(a);
        mesh.polygons.feature_indices.push_back(b);
        mesh.polygons.feature_indices.push_back(c);
        mesh.polygons.material_indices.push_back(0);
        mesh.polygons.lightmap_indices.push_back(-1);
        asset::PolygonFlagSet flg{};
        flg.is_outdoor   = 1;
        flg.sector_index = -1;
        mesh.polygons.flags.push_back(flg);
        };
      addTri(v00, v11, v01);
      addTri(v00, v10, v11);
      }
    }
  return mesh;
  }

Bounds makeWoodBoxBounds(float halfExtentCm) {
  Bounds box;
  const Tempest::Vec3 extents[2] = {
    {-halfExtentCm, -halfExtentCm, -halfExtentCm},
    { halfExtentCm,  halfExtentCm,  halfExtentCm}
    };
  box.assign(extents);
  return box;
  }

// ============================================================================
// 1. Physics: waterRay, cave vs flooded chamber, waterVelocityAt, viscosity, sleep wake & sweep
// ============================================================================
void testPhysicsWaterVolumes() {
  // 1a. waterRay dry -> flooded, covered culvert vs dry lower tunnel, sphere bounds, and velocity field.
  {
    DynamicWorld dyn(nullptr, makeFlatFloorMesh(-200.f, 2000.f));
    auto roofBody = dyn.collision().addCollisionBody(
        new JPH::BoxShape(JPH::Vec3(5.f, 0.2f, 5.f)),
        translateCm(0.f, 110.f, 0.f),
        0.5f,
        DynamicWorld::C_Object,
        false);
    (void)roofBody;

    WaterVolumes::Body boxBody;
    boxBody.id           = "phys:culvert";
    boxBody.shape        = WaterVolumes::Shape::Box;
    boxBody.center       = {0.f, 100.f, 0.f};
    boxBody.halfExtents  = {400.f, 100.f, 400.f}; // floorY = 0 cm
    boxBody.defaultLevel = 0.f;
    boxBody.level        = 0.f;
    boxBody.minLevel     = 0.f;
    boxBody.maxLevel     = 200.f;
    boxBody.viscosity    = 2.5f;
    boxBody.recoveryRate = 25.f;
    boxBody.flow         = {10.f, 0.f, 50.f};

    WaterVolumes::Body sphereBody;
    sphereBody.id           = "phys:pool_sphere";
    sphereBody.shape        = WaterVolumes::Shape::Sphere;
    sphereBody.center       = {1000.f, 100.f, 0.f};
    sphereBody.radius       = 100.f;
    sphereBody.defaultLevel = 150.f;
    sphereBody.level        = 150.f;
    sphereBody.minLevel     = 0.f;
    sphereBody.maxLevel     = 200.f;

    WaterVolumes::Port src;
    src.id      = "phys:src";
    src.bodyId  = "phys:culvert";
    src.pos     = {0.f, 50.f, -100.f};
    src.radius  = 200.f;
    src.rate    = 0.f;
    src.flow    = {0.f, 0.f, 200.f};
    src.enabled = true;

    WaterVolumes::Port sink;
    sink.id      = "phys:sink";
    sink.bodyId  = "phys:culvert";
    sink.pos     = {0.f, 50.f, 100.f};
    sink.radius  = 200.f;
    sink.rate    = 0.f;
    sink.flow    = {40.f, 0.f, 0.f};
    sink.enabled = true;

    WaterVolumes::Port radialSrc;
    radialSrc.id      = "phys:radial_src";
    radialSrc.bodyId  = "phys:culvert";
    radialSrc.pos     = {250.f, 50.f, 0.f};
    radialSrc.radius  = 100.f;
    radialSrc.rate    = 100.f;
    radialSrc.flow    = {0.f, 0.f, 0.f};
    radialSrc.enabled = false;

    dyn.waterVolumes().setBodiesAndPorts({boxBody, sphereBody}, {src, radialSrc}, {sink});

    // Dry before flooding (surface = 0 < from.y - stepHeight = 30)
    const auto dryRay = dyn.waterRay({0.f, 40.f, 0.f}, 10.f);
    CHECK(!dryRay.hasCol);

    // Flood culvert above the overhead roof slab at y = 110 cm.
    CHECK(dyn.waterVolumes().setBodyLevel("phys:culvert", 150.f));

    // Inside flooded chamber (from.y = 40 >= floorY - stepHeight = -10): roof at y = 110 must NOT occlude!
    const auto floodedChamber = dyn.waterRay({0.f, 40.f, 0.f}, 10.f);
    CHECK(floodedChamber.hasCol);
    CHECK(std::fabs(floodedChamber.wdepth - 150.f) < 1e-3f);

    // Lower dry tunnel strictly below floorY - stepHeight (from.y = -100 < -10): must stay dry!
    const auto lowerDryTunnel = dyn.waterRay({0.f, -100.f, 0.f}, 10.f);
    CHECK(!lowerDryTunnel.hasCol);

    // Sphere volume vertical boundary check
    CHECK(dyn.waterRay({1000.f, 20.f, 0.f}, 10.f).hasCol);
    CHECK(!dyn.waterRay({1090.f, 20.f, 0.f}, 10.f).hasCol);

    // Sphere upper-hemisphere surfaceY capping check (center={0,100,0}, radius=100, level=180)
    {
      DynamicWorld sphereDyn(nullptr, makeFlatFloorMesh(-200.f, 500.f));
      WaterVolumes::Body capSphere;
      capSphere.id           = "phys:cap_sphere";
      capSphere.shape        = WaterVolumes::Shape::Sphere;
      capSphere.center       = {0.f, 100.f, 0.f};
      capSphere.radius       = 100.f;
      capSphere.defaultLevel = 180.f;
      capSphere.level        = 180.f;
      capSphere.minLevel     = 0.f;
      capSphere.maxLevel     = 200.f;
      sphereDyn.waterVolumes().setBodiesAndPorts({capSphere}, {}, {});

      const auto centerRay = sphereDyn.waterRay({0.f, 20.f, 0.f}, 10.f);
      CHECK(centerRay.hasCol && std::fabs(centerRay.wdepth - 180.f) < 1e-3f);

      // At dx = 90 cm from center (0, 100, 0), 3D sphere cap is y = 100 + sqrt(100^2 - 90^2) ~= 143.59 cm.
      const auto upperSample = sphereDyn.waterVolumes().sample({90.f, 160.f, 0.f});
      CHECK(!upperSample.submerged);
      CHECK(!upperSample.insideHoriz || upperSample.surfaceY < 150.f);

      const auto upperRay = sphereDyn.waterRay({90.f, 160.f, 0.f}, 10.f);
      CHECK(!upperRay.hasCol);

      const auto innerSample = sphereDyn.waterVolumes().sample({90.f, 100.f, 0.f});
      CHECK(innerSample.submerged);
      CHECK(innerSample.surfaceY < 150.f);
      CHECK(innerSample.bodyIndex != WaterVolumes::kInvalidBodyIndex);
      CHECK(sphereDyn.waterVolumes().bodyIdAt(innerSample.bodyIndex) == "phys:cap_sphere");
      CHECK(sphereDyn.waterVolumes().bodyIdAt(WaterVolumes::kInvalidBodyIndex).empty());
    }

    const auto culvertSample = dyn.waterVolumes().sample({0.f, 50.f, 0.f});
    CHECK(culvertSample.submerged);
    CHECK(culvertSample.bodyIndex != WaterVolumes::kInvalidBodyIndex);
    CHECK(dyn.waterVolumes().bodyIdAt(culvertSample.bodyIndex) == "phys:culvert");

    const auto drySample = dyn.waterVolumes().sample({2000.f, 50.f, 0.f});
    CHECK(!drySample.insideHoriz);
    CHECK(drySample.bodyIndex == WaterVolumes::kInvalidBodyIndex);

    // waterVelocityAt combines body + enabled source + enabled sink (disabled port ignored)
    const auto vel = dyn.waterVelocityAt({0.f, 50.f, 0.f}, 150.f);
    CHECK(std::fabs(vel.viscosity - 2.5f) < 1e-4f);
    CHECK(std::fabs(vel.velocityMs.x - 0.30f) < 1e-4f);
    CHECK(std::fabs(vel.velocityMs.y - 0.00f) < 1e-4f);
    CHECK(std::fabs(vel.velocityMs.z - 1.50f) < 1e-4f);

    // Radial fallback when port.flow == {0,0,0} and enabled == true
    CHECK(dyn.waterVolumes().setSourceState("phys:radial_src", true, std::nullopt, std::nullopt, std::nullopt, std::nullopt));
    const auto radialVel = dyn.waterVelocityAt({300.f, 50.f, 0.f}, 150.f);
    // dist = 50 -> weight = 0.5, radial outward +x = 100 * 0.5 = 50 cm/s + body.flow.x (10) = 60 cm/s = 0.60 m/s
    CHECK(std::fabs(radialVel.velocityMs.x - 0.60f) < 1e-4f);

    // Overlapping enabled sources with max flow (1e5 cm/s) stay finite and clamped <= 1e5 cm/s.
    {
      DynamicWorld boundedDyn(nullptr, makeFlatFloorMesh(-200.f, 500.f));
      WaterVolumes::Body maxBody;
      maxBody.id           = "phys:max_flow_pool";
      maxBody.shape        = WaterVolumes::Shape::Box;
      maxBody.center       = {0.f, 100.f, 0.f};
      maxBody.halfExtents  = {400.f, 100.f, 400.f};
      maxBody.defaultLevel = 150.f;
      maxBody.level        = 150.f;
      maxBody.minLevel     = 0.f;
      maxBody.maxLevel     = 200.f;
      maxBody.flow         = {WaterVolumes::kMaxFlowComponentCmS, 0.f, 0.f};

      WaterVolumes::Port s1;
      s1.id      = "phys:max_src1";
      s1.bodyId  = "phys:max_flow_pool";
      s1.pos     = {0.f, 50.f, 0.f};
      s1.radius  = 200.f;
      s1.flow    = {WaterVolumes::kMaxFlowComponentCmS, 0.f, 0.f};
      s1.enabled = true;

      WaterVolumes::Port s2 = s1;
      s2.id                 = "phys:max_src2";

      boundedDyn.waterVolumes().setBodiesAndPorts({maxBody}, {s1, s2}, {});
      const auto maxSample = boundedDyn.waterVolumes().sample({0.f, 50.f, 0.f});
      CHECK(maxSample.submerged);
      CHECK(std::isfinite(maxSample.flowCmS.x) && std::isfinite(maxSample.flowCmS.y) && std::isfinite(maxSample.flowCmS.z));
      CHECK(std::fabs(maxSample.flowCmS.x) <= WaterVolumes::kMaxFlowComponentCmS + 1e-3f);
      CHECK(std::fabs(maxSample.flowCmS.x - WaterVolumes::kMaxFlowComponentCmS) < 1e-2f);

      const auto maxVel = boundedDyn.waterVelocityAt({0.f, 50.f, 0.f}, 150.f);
      CHECK(std::isfinite(maxVel.velocityMs.x) && std::isfinite(maxVel.velocityMs.y) && std::isfinite(maxVel.velocityMs.z));
      CHECK(std::fabs(maxVel.velocityMs.x) <= WaterVolumes::kMaxFlowComponentCmS * 0.01f + 1e-3f);
      CHECK(std::fabs(maxVel.velocityMs.x - 1000.f) < 1e-1f);
    }

    // Balanced high-rate sources/sinks (2x80000 - 2x80000 = 0) must not drift due to intermediate clamping.
    {
      WaterVolumes balVols;
      WaterVolumes::Body balBody;
      balBody.id           = "phys:balanced_basin";
      balBody.shape        = WaterVolumes::Shape::Box;
      balBody.center       = {0.f, 500.f, 0.f};
      balBody.halfExtents  = {200.f, 500.f, 200.f};
      balBody.defaultLevel = 500.f;
      balBody.level        = 500.f;
      balBody.minLevel     = 0.f;
      balBody.maxLevel     = 1000.f;
      balBody.persistent   = true;

      WaterVolumes::Port s1;
      s1.id      = "phys:bal_src1";
      s1.bodyId  = "phys:balanced_basin";
      s1.pos     = {0.f, 50.f, 0.f};
      s1.radius  = 100.f;
      s1.rate    = 80000.f;
      s1.enabled = true;
      WaterVolumes::Port s2 = s1;
      s2.id                 = "phys:bal_src2";

      WaterVolumes::Port k1;
      k1.id      = "phys:bal_sink1";
      k1.bodyId  = "phys:balanced_basin";
      k1.pos     = {0.f, 50.f, 0.f};
      k1.radius  = 100.f;
      k1.rate    = 80000.f;
      k1.enabled = true;
      WaterVolumes::Port k2 = k1;
      k2.id                 = "phys:bal_sink2";

      balVols.setBodiesAndPorts({balBody}, {s1, s2}, {k1, k2});
      balVols.step(0.001f);
      const auto* b = balVols.findBody("phys:balanced_basin");
      CHECK(b != nullptr && std::abs(b->level - 500.f) < 1e-3f);
    }
  }

  // 1b. Viscosity 1.0 baseline vs viscosity 6.0 drag on dynamic wood boxes.
  {
    const Bounds box = makeWoodBoxBounds(20.f);
    auto runViscosityTrial = [&](float viscosity) -> float {
      DynamicWorld dyn(nullptr, makeFlatFloorMesh(-200.f, 1500.f));
      dyn.setBuoyancyEnabled(true);

      WaterVolumes::Body body;
      body.id           = "phys:visc_pool";
      body.shape        = WaterVolumes::Shape::Box;
      body.center       = {0.f, 100.f, 0.f};
      body.halfExtents  = {1000.f, 200.f, 1000.f};
      body.defaultLevel = 150.f;
      body.level        = 150.f;
      body.minLevel     = -100.f;
      body.maxLevel     = 300.f;
      body.viscosity    = viscosity;
      body.flow         = {0.f, 0.f, 0.f};
      dyn.waterVolumes().setBodiesAndPorts({body}, {}, {});

      auto crate = dyn.addDynamicObj(translateCm(0.f, 60.f, 0.f), box, asset::MaterialGroup::WOOD);
      // Settle briefly vertically before horizontal impulse.
      for(int i = 0; i < 15; ++i)
        dyn.tick(17);
      const float zStart = crate.position().z;
      CHECK(crate.addImpulse(Tempest::Vec3{0.f, 0.f, 180.f}));
      for(int i = 0; i < 30; ++i)
        dyn.tick(17);
      return crate.position().z - zStart;
      };

    const float distVisc1 = runViscosityTrial(1.0f);
    const float distVisc6 = runViscosityTrial(6.0f);
    CHECK(distVisc1 > 30.f);
    CHECK(distVisc6 > 1.f);
    CHECK(distVisc6 < distVisc1 * 0.70f);
  }

  // 1c. Sleeping dry dynamic wood box wakes up on flood and gets swept downstream (+z).
  {
    DynamicWorld dyn(nullptr, makeFlatFloorMesh(0.f, 2000.f));
    dyn.setBuoyancyEnabled(true);

    WaterVolumes::Body canal;
    canal.id           = "phys:canal";
    canal.shape        = WaterVolumes::Shape::Box;
    canal.center       = {0.f, 80.f, 400.f};
    canal.halfExtents  = {800.f, 120.f, 1200.f}; // floorY = -40 cm
    canal.defaultLevel = -20.f;
    canal.level        = -20.f; // strictly below dry floor at y = 0 cm
    canal.minLevel     = -40.f;
    canal.maxLevel     = 200.f;
    canal.viscosity    = 1.2f;
    canal.recoveryRate = 0.f;
    canal.flow         = {0.f, 0.f, 260.f};
    dyn.waterVolumes().setBodiesAndPorts({canal}, {}, {});

    const Bounds box = makeWoodBoxBounds(20.f);
    auto crate = dyn.addDynamicObj(translateCm(0.f, 22.f, 0.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600 && !crate.isSleeping(); ++i)
      dyn.tick(17);
    CHECK(crate.isSleeping());
    const float dryZ = crate.position().z;

    // Flood canal above the resting box.
    CHECK(dyn.waterVolumes().setBodyLevel("phys:canal", 140.f));
    for(int i = 0; i < 120; ++i)
      dyn.tick(17);

    const auto floodedPos = crate.position();
    CHECK(floodedPos.y > 60.f);
    CHECK(floodedPos.z > dryZ + 80.f);
  }

  // 1d. Draining/resetting a basin wakes a sleeping floating wood box so it drops instead of hovering,
  //     and waterRevision changes inside the basin while remaining unchanged outside.
  {
    DynamicWorld dyn(nullptr, makeFlatFloorMesh(0.f, 2000.f));
    dyn.setBuoyancyEnabled(true);

    WaterVolumes::Body basin;
    basin.id           = "phys:drain_basin";
    basin.shape        = WaterVolumes::Shape::Box;
    basin.center       = {0.f, 80.f, 0.f};
    basin.halfExtents  = {400.f, 120.f, 400.f}; // floorY = -40 cm, x/z in [-400, 400]
    basin.defaultLevel = -20.f;
    basin.level        = 140.f;
    basin.minLevel     = -40.f;
    basin.maxLevel     = 200.f;
    basin.viscosity    = 1.0f;
    basin.recoveryRate = 0.f;
    basin.flow         = {0.f, 0.f, 0.f};
    basin.persistent   = true;
    dyn.waterVolumes().setBodiesAndPorts({basin}, {}, {});

    const Tempest::Vec3 insidePos{0.f, 50.f, 0.f};
    const Tempest::Vec3 outsidePos{1500.f, 50.f, 1500.f};
    const uint32_t revInBefore  = dyn.waterRevision(insidePos);
    const uint32_t revOutBefore = dyn.waterRevision(outsidePos);

    const Bounds box = makeWoodBoxBounds(20.f);
    auto floatCrate = dyn.addDynamicObj(translateCm(0.f, 130.f, 0.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600 && !floatCrate.isSleeping(); ++i)
      dyn.tick(17);
    CHECK(floatCrate.isSleeping());
    CHECK(floatCrate.position().y > 100.f);

    // Drain / reset basin immediately below the dry floor at y = 0 cm.
    CHECK(dyn.waterVolumes().resetBody("phys:drain_basin", /*immediate=*/true));
    CHECK(dyn.waterRevision(insidePos) != revInBefore);
    CHECK(dyn.waterRevision(outsidePos) == revOutBefore);

    for(int i = 0; i < 120; ++i)
      dyn.tick(17);

    CHECK(floatCrate.position().y < 35.f);
  }

  // 1e. Sleeping dry dynamic wood box positioned above geometric box top (y=100) yet below max_level (500)
  //     must still wake and float when water rises to 400.
  {
    DynamicWorld dyn(nullptr, makeFlatFloorMesh(275.f, 2000.f));
    dyn.setBuoyancyEnabled(true);

    WaterVolumes::Body body;
    body.id           = "phys:high_max_basin";
    body.shape        = WaterVolumes::Shape::Box;
    body.center       = {0.f, 0.f, 0.f};
    body.halfExtents  = {400.f, 100.f, 400.f};
    body.defaultLevel = 0.f;
    body.level        = 0.f;
    body.minLevel     = 0.f;
    body.maxLevel     = 500.f;
    body.persistent   = true;
    dyn.waterVolumes().setBodiesAndPorts({body}, {}, {});

    const Bounds box = makeWoodBoxBounds(20.f);
    auto crate = dyn.addDynamicObj(translateCm(0.f, 300.f, 0.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600 && !crate.isSleeping(); ++i)
      dyn.tick(17);
    CHECK(crate.isSleeping());

    CHECK(dyn.waterVolumes().setBodyLevel("phys:high_max_basin", 400.f, true));
    const auto floodedRay = dyn.waterRay({0.f, 300.f, 0.f}, 10.f);
    CHECK(floodedRay.hasCol && floodedRay.wdepth > 90.f);

    for(int i = 0; i < 120; ++i)
      dyn.tick(17);

    CHECK(!crate.isSleeping() || crate.position().y > 320.f);
    CHECK(crate.position().y > 320.f);
  }

  // 1f. Distant unchanged basin sleeper stays asleep when a separate distant basin changes level.
  {
    DynamicWorld dyn(nullptr, makeFlatFloorMesh(0.f, 3000.f));
    dyn.setBuoyancyEnabled(true);

    WaterVolumes::Body farSettled;
    farSettled.id           = "phys:far_settled_basin";
    farSettled.shape        = WaterVolumes::Shape::Box;
    farSettled.center       = {0.f, 80.f, 0.f};
    farSettled.halfExtents  = {200.f, 120.f, 200.f};
    farSettled.defaultLevel = 140.f;
    farSettled.level        = 140.f;
    farSettled.minLevel     = -40.f;
    farSettled.maxLevel     = 200.f;
    farSettled.flow         = {0.f, 0.f, 0.f};
    farSettled.persistent   = true;

    WaterVolumes::Body distantBasin;
    distantBasin.id           = "phys:distant_basin";
    distantBasin.shape        = WaterVolumes::Shape::Box;
    distantBasin.center       = {2000.f, 80.f, 0.f};
    distantBasin.halfExtents  = {200.f, 120.f, 200.f};
    distantBasin.defaultLevel = 40.f;
    distantBasin.level        = 40.f;
    distantBasin.minLevel     = -40.f;
    distantBasin.maxLevel     = 200.f;
    distantBasin.flow         = {0.f, 0.f, 0.f};
    distantBasin.persistent   = true;

    dyn.waterVolumes().setBodiesAndPorts({farSettled, distantBasin}, {}, {});

    const Bounds box = makeWoodBoxBounds(20.f);
    auto crateFar = dyn.addDynamicObj(translateCm(0.f, 130.f, 0.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600 && !crateFar.isSleeping(); ++i)
      dyn.tick(17);
    CHECK(crateFar.isSleeping());

    CHECK(dyn.waterVolumes().setBodyLevel("phys:distant_basin", 180.f, true));
    for(int i = 0; i < 10; ++i)
      dyn.tick(17);
    CHECK(crateFar.isSleeping());
  }

  // 1g. Distinct ownerTag allows duplicate body/port IDs to step, mutate, and query independently.
  {
    WaterVolumes vols;
    WaterVolumes::Body b0;
    b0.id           = "shared:basin";
    b0.ownerTag     = 0u;
    b0.shape        = WaterVolumes::Shape::Box;
    b0.center       = {0.f, 100.f, 0.f};
    b0.halfExtents  = {100.f, 100.f, 100.f};
    b0.defaultLevel = 20.f;
    b0.level        = 20.f;
    b0.minLevel     = 0.f;
    b0.maxLevel     = 200.f;
    b0.persistent   = true;

    WaterVolumes::Body b1 = b0;
    b1.ownerTag           = 1u;
    b1.center             = {500.f, 100.f, 0.f};
    b1.defaultLevel       = 30.f;
    b1.level              = 30.f;

    WaterVolumes::Port s0;
    s0.id       = "shared:src";
    s0.bodyId   = "shared:basin";
    s0.ownerTag = 0u;
    s0.pos      = {0.f, 40.f, 0.f};
    s0.radius   = 80.f;
    s0.rate     = 40.f;
    s0.flow     = {0.f, 0.f, 100.f};
    s0.enabled  = true;

    WaterVolumes::Port s1;
    s1.id       = "shared:src";
    s1.bodyId   = "shared:basin";
    s1.ownerTag = 1u;
    s1.pos      = {500.f, 40.f, 0.f};
    s1.radius   = 80.f;
    s1.rate     = 10.f;
    s1.flow     = {0.f, 0.f, 200.f};
    s1.enabled  = false;

    vols.setBodiesAndPorts({b0, b1}, {s0, s1}, {});
    CHECK(vols.findBody("shared:basin", 0u) != nullptr && vols.findBody("shared:basin", 0u)->ownerTag == 0u);
    CHECK(vols.findBody("shared:basin", 1u) != nullptr && vols.findBody("shared:basin", 1u)->ownerTag == 1u);
    CHECK(vols.findSource("shared:src", 0u) != nullptr && vols.findSource("shared:src", 0u)->ownerTag == 0u);
    CHECK(vols.findSource("shared:src", 1u) != nullptr && vols.findSource("shared:src", 1u)->ownerTag == 1u);

    vols.step(1.0f);
    CHECK(std::fabs(vols.findBody("shared:basin", 0u)->level - 60.f) < 1e-3f);
    CHECK(std::fabs(vols.findBody("shared:basin", 1u)->level - 30.f) < 1e-3f);

    CHECK(vols.setBodyLevel("shared:basin", 120.f, true, 1u));
    CHECK(vols.setSourceState("shared:src", true, std::nullopt, std::nullopt, std::nullopt, std::nullopt, 1u));

    const auto q0 = vols.sample({0.f, 40.f, 0.f});
    const auto q1 = vols.sample({500.f, 40.f, 0.f});
    CHECK(q0.submerged && std::fabs(q0.surfaceY - 60.f) < 1e-3f && std::fabs(q0.flowCmS.z - 100.f) < 1e-3f);
    CHECK(q1.submerged && std::fabs(q1.surfaceY - 120.f) < 1e-3f && std::fabs(q1.flowCmS.z - 200.f) < 1e-3f);
  }

  // 1h. PRRT_kwDOVE4YF87KFq9W: WaterVolumes clamps/rejects 1e9 coords/levels at kMaxCoordCm (1e6)
  //     and NpcItem::testMove / tryMove bounds huge vertical displacement subdivisions.
  {
    WaterVolumes boundVols;
    WaterVolumes::Body b;
    b.id           = "phys:coord_clamped";
    b.shape        = WaterVolumes::Shape::Box;
    b.center       = {1.0e9f, 0.f, 0.f};
    b.halfExtents  = {1.0e9f, 100.f, 100.f};
    b.minLevel     = -1.0e9f;
    b.maxLevel     = 1.0e9f;
    b.defaultLevel = 1.0e9f;
    b.level        = 1.0e9f;
    boundVols.setBodiesAndPorts({b}, {}, {});

    const auto* clamped = boundVols.findBody("phys:coord_clamped");
    CHECK(clamped != nullptr);
    CHECK(std::fabs(clamped->center.x - WaterVolumes::kMaxCoordCm) < 1.f);
    CHECK(std::fabs(clamped->halfExtents.x - WaterVolumes::kMaxCoordCm) < 1.f);
    CHECK(std::fabs(clamped->maxLevel - WaterVolumes::kMaxCoordCm) < 1.f);
    CHECK(std::fabs(clamped->level - WaterVolumes::kMaxCoordCm) < 1.f);
    CHECK(!boundVols.setBodyLevel("phys:coord_clamped", 1.0e9f));
    CHECK(std::fabs(clamped->level - WaterVolumes::kMaxCoordCm) < 1.f);

    DynamicWorld moveDyn(nullptr, makeFlatFloorMesh(0.f, 500.f));
    auto npc = moveDyn.addGhostObj(nullptr);
    npc.setPosition({0.f, 50.f, 0.f});
    DynamicWorld::CollisionTest moveCol;
    CHECK(npc.testMove({0.f, 1.0e8f, 0.f}, moveCol));
    const auto mc = npc.tryMove({0.f, 1.0e8f, 0.f}, moveCol);
    CHECK(mc == DynamicWorld::MC_OK || mc == DynamicWorld::MC_Partial || mc == DynamicWorld::MC_Fail);
    CHECK(std::isfinite(npc.position().y));
  }

  // 1i. PRRT_kwDOVE4YF87KGUqY: O(1) bodyMayFlow short-circuit for 512+512 enabled zero-flow ports
  //     and sleeping wet bodies do not churn on unchanged calm volumes.
  {
    WaterVolumes zeroFlowVols;
    WaterVolumes::Body zb;
    zb.id           = "phys:zero_flow_basin";
    zb.shape        = WaterVolumes::Shape::Box;
    zb.center       = {0.f, 100.f, 0.f};
    zb.halfExtents  = {1000.f, 100.f, 1000.f};
    zb.defaultLevel = 80.f;
    zb.level        = 80.f;
    zb.minLevel     = 0.f;
    zb.maxLevel     = 200.f;

    std::vector<WaterVolumes::Port> zSources(512);
    std::vector<WaterVolumes::Port> zSinks(512);
    for(size_t i = 0; i < 512; ++i) {
      zSources[i].id      = "phys:zsrc_" + std::to_string(i);
      zSources[i].bodyId  = "phys:zero_flow_basin";
      zSources[i].pos     = {float(i), 50.f, 0.f};
      zSources[i].radius  = 300.f;
      zSources[i].rate    = 0.f;
      zSources[i].enabled = true;

      zSinks[i].id        = "phys:zsnk_" + std::to_string(i);
      zSinks[i].bodyId    = "phys:zero_flow_basin";
      zSinks[i].pos       = {float(i), 50.f, 100.f};
      zSinks[i].radius    = 300.f;
      zSinks[i].rate      = 0.f;
      zSinks[i].enabled   = true;
      }

    zeroFlowVols.setBodiesAndPorts({zb}, zSources, zSinks);
    CHECK(!zeroFlowVols.bodyMayFlow(0));
    const auto s0 = zeroFlowVols.sample({50.f, 40.f, 0.f});
    CHECK(s0.submerged && s0.flowCmS.quadLength() == 0.f);

    CHECK(zeroFlowVols.setSourceState("phys:zsrc_10", std::nullopt, std::nullopt,
                                      Tempest::Vec3{40.f, 0.f, 0.f}, std::nullopt, std::nullopt));
    CHECK(zeroFlowVols.bodyMayFlow(0));
    const auto s1 = zeroFlowVols.sample({10.f, 50.f, 0.f});
    CHECK(s1.submerged && s1.flowCmS.x > 30.f);

    CHECK(zeroFlowVols.setSourceState("phys:zsrc_10", std::nullopt, std::nullopt,
                                      Tempest::Vec3{0.f, 0.f, 0.f}, std::nullopt, std::nullopt));
    CHECK(!zeroFlowVols.bodyMayFlow(0));

    CHECK(zeroFlowVols.setBodyFlow("phys:zero_flow_basin", {20.f, 0.f, 0.f}));
    CHECK(zeroFlowVols.bodyMayFlow(0));
    CHECK(zeroFlowVols.resetBody("phys:zero_flow_basin", false));
    CHECK(!zeroFlowVols.bodyMayFlow(0));
  }

  // 1j. PRRT_kwDOVE4YF87KIIBc: Spatial grid indexing for 512 active sources + 512 active sinks.
  {
    WaterVolumes gridVols;
    WaterVolumes::Body gb;
    gb.id           = "phys:grid_basin";
    gb.shape        = WaterVolumes::Shape::Box;
    gb.center       = {50000.f, 100.f, 50000.f};
    gb.halfExtents  = {60000.f, 100.f, 60000.f};
    gb.defaultLevel = 80.f;
    gb.level        = 80.f;
    gb.minLevel     = 0.f;
    gb.maxLevel     = 200.f;

    std::vector<WaterVolumes::Port> gSources(512);
    std::vector<WaterVolumes::Port> gSinks(512);
    for(size_t i = 0; i < 512; ++i) {
      const float px = float((i % 32) * 3000);
      const float pz = float((i / 32) * 3000);
      gSources[i].id      = "phys:gsrc_" + std::to_string(i);
      gSources[i].bodyId  = "phys:grid_basin";
      gSources[i].pos     = {px, 50.f, pz};
      gSources[i].radius  = 200.f;
      gSources[i].rate    = 10.f;
      gSources[i].enabled = true;

      gSinks[i].id        = "phys:gsnk_" + std::to_string(i);
      gSinks[i].bodyId    = "phys:grid_basin";
      gSinks[i].pos       = {px + 1000.f, 50.f, pz + 1000.f};
      gSinks[i].radius    = 200.f;
      gSinks[i].rate      = 10.f;
      gSinks[i].enabled   = true;
      }

    gridVols.setBodiesAndPorts({gb}, gSources, gSinks);
    CHECK(gridVols.bodyMayFlow(0));

    // Near source 35 (x=9000, z=3000): outward +X flow at (9050, 50, 3000) -> 10 * (1 - 50/200) = 7.5 cm/s.
    const auto sgSrc = gridVols.sample({9050.f, 50.f, 3000.f});
    CHECK(sgSrc.submerged && std::fabs(sgSrc.flowCmS.x - 7.5f) < 1e-2f && std::fabs(sgSrc.flowCmS.z) < 1e-2f);

    // Near sink 35 (x=10000, z=4000): inward -X flow at (10050, 50, 4000) -> -7.5 cm/s.
    const auto sgSnk = gridVols.sample({10050.f, 50.f, 4000.f});
    CHECK(sgSnk.submerged && std::fabs(sgSnk.flowCmS.x + 7.5f) < 1e-2f && std::fabs(sgSnk.flowCmS.z) < 1e-2f);

    // Outside every port radius inside the grid: exactly 0 flow.
    const auto sgEmpty = gridVols.sample({9500.f, 50.f, 3500.f});
    CHECK(sgEmpty.submerged && sgEmpty.flowCmS.quadLength() < 1e-4f);

    // Wide port covering many grid cells falls into globalIndices and still contributes.
    CHECK(gridVols.setSourceState("phys:gsrc_0", std::nullopt, std::nullopt,
                                  Tempest::Vec3{2.f, 0.f, 0.f}, 50000.f, std::nullopt));
    const auto sgWide = gridVols.sample({9500.f, 50.f, 3500.f});
    CHECK(sgWide.submerged && sgWide.flowCmS.x > 1.f);
  }

  // 1k. PRRT_kwDOVE4YF87KI_y_: Drained Box/Cylinder below geometric floor returns no surface.
  {
    WaterVolumes emptyVols;
    WaterVolumes::Body boxBody;
    boxBody.id           = "phys:drained_box";
    boxBody.shape        = WaterVolumes::Shape::Box;
    boxBody.center       = {0.f, 50.f, 0.f};
    boxBody.halfExtents  = {500.f, 50.f, 500.f}; // floorY = 0
    boxBody.minLevel     = -50.f;
    boxBody.maxLevel     = 100.f;
    boxBody.defaultLevel = -25.f;
    boxBody.level        = -25.f;

    WaterVolumes::Body cylBody;
    cylBody.id           = "phys:drained_cyl";
    cylBody.shape        = WaterVolumes::Shape::Cylinder;
    cylBody.center       = {2000.f, 50.f, 0.f};
    cylBody.radius       = 400.f;
    cylBody.halfHeight   = 50.f; // floorY = 0
    cylBody.minLevel     = -50.f;
    cylBody.maxLevel     = 100.f;
    cylBody.defaultLevel = -25.f;
    cylBody.level        = -25.f;

    emptyVols.setBodiesAndPorts({boxBody, cylBody}, {}, {});
    const auto surfBox = emptyVols.surfaceAt(0.f, 50.f, 0.f, 100.1f);
    const auto surfCyl = emptyVols.surfaceAt(2000.f, 50.f, 0.f, 100.1f);
    const auto sampBox = emptyVols.sample({0.f, 50.f, 0.f});
    CHECK(!surfBox.insideHoriz && !surfBox.submerged);
    CHECK(!surfCyl.insideHoriz && !surfCyl.submerged);
    CHECK(!sampBox.insideHoriz && !sampBox.submerged);
    CHECK(!emptyVols.mayMeet(0.f, 0.f, -50.f));
    CHECK(!emptyVols.mayMeet(2000.f, 0.f, -50.f));
    CHECK(!emptyVols.overlapsAabb({-100.f, -50.f, -100.f}, {100.f, 150.f, 100.f}));

    DynamicWorld emptyDyn(nullptr, makeFlatFloorMesh(-200.f, 5000.f));
    emptyDyn.waterVolumes().setBodiesAndPorts({boxBody, cylBody}, {}, {});
    CHECK(!emptyDyn.waterRay({0.f, 50.f, 0.f}, 100.1f).hasCol);
  }

  // 1l. PRRT_kwDOVE4YF87KJCdZ: Coincident port collapsing & overlap bounds.
  {
    WaterVolumes overlapVols;
    WaterVolumes::Body ob;
    ob.id           = "phys:overlap_basin";
    ob.shape        = WaterVolumes::Shape::Box;
    ob.center       = {0.f, 100.f, 0.f};
    ob.halfExtents  = {10000.f, 100.f, 10000.f};
    ob.defaultLevel = 80.f;
    ob.level        = 80.f;
    ob.minLevel     = 0.f;
    ob.maxLevel     = 200.f;

    std::vector<WaterVolumes::Port> oSources(512);
    std::vector<WaterVolumes::Port> oSinks(512);
    for(size_t i = 0; i < 512; ++i) {
      oSources[i].id      = "phys:osrc_" + std::to_string(i);
      oSources[i].bodyId  = "phys:overlap_basin";
      oSources[i].pos     = {0.f, 50.f, 0.f};
      oSources[i].radius  = 5000.f;
      oSources[i].rate    = 10.f;
      oSources[i].enabled = true;

      oSinks[i].id        = "phys:osnk_" + std::to_string(i);
      oSinks[i].bodyId    = "phys:overlap_basin";
      oSinks[i].pos       = {0.f, 50.f, 0.f};
      oSinks[i].radius    = 5000.f;
      oSinks[i].rate      = 10.f;
      oSinks[i].enabled   = true;
      }

    overlapVols.setBodiesAndPorts({ob}, oSources, oSinks);
    CHECK(!overlapVols.bodyMayFlow(0));

    for(auto& sk : oSinks)
      sk.rate = 2.f;
    overlapVols.setBodiesAndPorts({ob}, oSources, oSinks);
    CHECK(overlapVols.bodyMayFlow(0));
    const auto sNet = overlapVols.sample({1000.f, 50.f, 0.f});
    // Net signedRate = 512 * (10 - 2) = 4096; weight at 1000/5000 = 0.8 -> 3276.8 cm/s
    CHECK(sNet.submerged && std::fabs(sNet.flowCmS.x - 3276.8f) < 1.f);

    // PRRT_kwDOVE4YF87KJc1u: >16 distinct large-radius ports must never drop 17th port's flow.
    std::vector<WaterVolumes::Port> overflowSources;
    for(int i = 0; i < 16; ++i) {
      WaterVolumes::Port p;
      p.id      = "phys:high_" + std::to_string(i);
      p.bodyId  = "phys:overlap_basin";
      p.pos     = {float(i * 10), 2000.f, 0.f}; // vertically out of range of y=50
      p.radius  = 1500.f;
      p.flow    = {10.f, 0.f, 0.f};
      p.enabled = true;
      overflowSources.push_back(p);
      }
    WaterVolumes::Port p17;
    p17.id      = "phys:low_17";
    p17.bodyId  = "phys:overlap_basin";
    p17.pos     = {0.f, 50.f, 0.f};
    p17.radius  = 5000.f;
    p17.flow    = {100.f, 0.f, 0.f};
    p17.enabled = true;
    overflowSources.push_back(p17);
    overlapVols.setBodiesAndPorts({ob}, overflowSources, {});
    const auto s17 = overlapVols.sample({0.f, 50.f, 0.f});
    CHECK(s17.submerged && std::fabs(s17.flowCmS.x - 100.f) < 1e-2f);
  }

  // 1m. PRRT_kwDOVE4YF87KJ5YT: Spatial body grid handles 256 bodies for sample, surfaceAt, mayMeet, revisionAt.
  {
    WaterVolumes bodyGridVols;
    std::vector<WaterVolumes::Body> bodies(256);
    for(size_t i = 0; i < 256; ++i) {
      const float bx = float((i % 16) * 2000);
      const float bz = float((i / 16) * 2000);
      bodies[i].id           = "phys:gb_" + std::to_string(i);
      bodies[i].shape        = WaterVolumes::Shape::Box;
      bodies[i].center       = {bx, 100.f, bz};
      bodies[i].halfExtents  = {200.f, 100.f, 200.f}; // floorY = 0
      bodies[i].defaultLevel = 80.f + float(i % 10);
      bodies[i].level        = bodies[i].defaultLevel;
      bodies[i].minLevel     = 0.f;
      bodies[i].maxLevel     = 200.f;
      }
    bodyGridVols.setBodiesAndPorts(std::move(bodies), {}, {});

    // Body 137: ix=9 (18000), iz=8 (16000), level=87
    const auto hitSample = bodyGridVols.sample({18000.f, 50.f, 16000.f});
    const auto hitSurf   = bodyGridVols.surfaceAt(18000.f, 120.f, 16000.f, 60.f);
    CHECK(hitSample.submerged && hitSample.bodyIndex == 137 && std::fabs(hitSample.surfaceY - 87.f) < 1e-3f);
    CHECK(hitSurf.insideHoriz && hitSurf.bodyIndex == 137 && std::fabs(hitSurf.surfaceY - 87.f) < 1e-3f);
    CHECK(bodyGridVols.mayMeet(18000.f, 16000.f, 80.f));

    // Empty gap between bodies and far dry coordinates miss quickly.
    CHECK(!bodyGridVols.surfaceAt(19000.f, 120.f, 16000.f, 60.f).insideHoriz);
    CHECK(!bodyGridVols.surfaceAt(500000.f, 120.f, 500000.f, 60.f).insideHoriz);
    CHECK(!bodyGridVols.mayMeet(500000.f, 500000.f, 0.f));

    const uint64_t rNearBefore = bodyGridVols.revisionAt({18000.f, 50.f, 16000.f});
    const uint64_t rFarBefore  = bodyGridVols.revisionAt({500000.f, 50.f, 500000.f});
    CHECK(bodyGridVols.setBodyLevel("phys:gb_137", 120.f));
    CHECK(bodyGridVols.revisionAt({18000.f, 50.f, 16000.f}) != rNearBefore);
    CHECK(bodyGridVols.revisionAt({500000.f, 50.f, 500000.f}) == rFarBefore);
  }

  // 1n. PRRT_kwDOVE4YF87KK8NH & PRRT_kwDOVE4YF87KK8NK: BVH over 256 long X strips separated in Z
  //     and overlapsChangedAabb filtering for 1,000,000 cm cylinder AABB corners.
  {
    WaterVolumes bvhVols;
    std::vector<WaterVolumes::Body> strips(256);
    for(size_t i = 0; i < 255; ++i) {
      strips[i].id           = "phys:strip_" + std::to_string(i);
      strips[i].shape        = WaterVolumes::Shape::Box;
      strips[i].center       = {0.f, 100.f, float(i * 1000)};
      strips[i].halfExtents  = {500000.f, 100.f, 100.f};
      strips[i].defaultLevel = 80.f;
      strips[i].level        = 80.f;
      strips[i].minLevel     = 0.f;
      strips[i].maxLevel     = 200.f;
      }
    strips[255].id           = "phys:big_cyl";
    strips[255].shape        = WaterVolumes::Shape::Cylinder;
    strips[255].center       = {0.f, 100.f, -400000.f};
    strips[255].radius       = 500000.f;
    strips[255].halfHeight   = 100.f;
    strips[255].defaultLevel = 80.f;
    strips[255].level        = 80.f;
    strips[255].minLevel     = 0.f;
    strips[255].maxLevel     = 200.f;
    bvhVols.setBodiesAndPorts(std::move(strips), {}, {});

    const auto stripHit = bvhVols.surfaceAt(250000.f, 120.f, 123000.f, 60.f);
    CHECK(stripHit.insideHoriz && stripHit.bodyIndex == 123);
    CHECK(!bvhVols.surfaceAt(250000.f, 120.f, 123500.f, 60.f).insideHoriz);

    const uint64_t revBefore = bvhVols.revision();
    CHECK(bvhVols.setBodyLevel("phys:big_cyl", 90.f));
    // AABB corner of big_cyl outside cylinder radius returns false cleanly
    CHECK(!bvhVols.overlapsChangedAabb(revBefore, {490000.f, 0.f, -400000.f + 490000.f},
                                      {495000.f, 150.f, -400000.f + 495000.f}));
    // Unchanged strip returns false for overlapsChangedAabb, true for overlapsAabb
    CHECK(bvhVols.overlapsAabb({-10.f, 0.f, 123000.f - 10.f}, {10.f, 150.f, 123000.f + 10.f}));
    CHECK(!bvhVols.overlapsChangedAabb(revBefore, {-10.f, 0.f, 123000.f - 10.f}, {10.f, 150.f, 123000.f + 10.f}));
  }

  // 1o. PRRT_kwDOVE4YF87KLdxV: 256 overlapping bodies with inflated maxLevel and varying/dry
  //     current levels maintain tight current-surface BVH bounds and maxSurfaceY pruning.
  {
    WaterVolumes overlapBvhVols;
    std::vector<WaterVolumes::Body> stacked(256);
    for(size_t i = 0; i < 256; ++i) {
      stacked[i].id           = "phys:ov_" + std::to_string(i);
      stacked[i].shape        = WaterVolumes::Shape::Box;
      stacked[i].center       = {0.f, 100.f, 0.f};
      stacked[i].halfExtents  = {2000.f, 100.f, 2000.f}; // floorY = 0
      stacked[i].minLevel     = -500.f;
      stacked[i].maxLevel     = 50000.f;
      stacked[i].defaultLevel = 50.f + float(i); // highest is index 255 at y=305
      stacked[i].level        = stacked[i].defaultLevel;
      }
    overlapBvhVols.setBodiesAndPorts(std::move(stacked), {}, {});

    const auto surfHit = overlapBvhVols.surfaceAt(0.f, 290.f, 0.f, 60.f);
    CHECK(surfHit.insideHoriz && surfHit.bodyIndex == 255 && std::fabs(surfHit.surfaceY - 305.f) < 1e-3f);
    const auto sampHit = overlapBvhVols.sample({0.f, 200.f, 0.f});
    CHECK(sampHit.submerged && sampHit.bodyIndex == 255 && std::fabs(sampHit.surfaceY - 305.f) < 1e-3f);
    // Above current max surface (305), despite inflated maxLevel=50000
    CHECK(!overlapBvhVols.surfaceAt(0.f, 400.f, 0.f, 60.f).insideHoriz);
    CHECK(!overlapBvhVols.mayMeet(0.f, 0.f, 350.f));
    CHECK(!overlapBvhVols.overlapsAabb({-10.f, 350.f, -10.f}, {10.f, 400.f, 10.f}));

    // Lower highest body completely dry (< floorY = 0): next highest (254 at 304) becomes winner,
    // and raising 255 back to 310 updates BVH active bounds immediately.
    const uint64_t revPreDry = overlapBvhVols.revision();
    CHECK(overlapBvhVols.setBodyLevel("phys:ov_255", -100.f));
    const auto nextHit = overlapBvhVols.surfaceAt(0.f, 290.f, 0.f, 60.f);
    CHECK(nextHit.insideHoriz && nextHit.bodyIndex == 254 && std::fabs(nextHit.surfaceY - 304.f) < 1e-3f);
    CHECK(!overlapBvhVols.overlapsChangedAabb(revPreDry, {-10.f, 10.f, -10.f}, {10.f, 100.f, 10.f}));
    const uint64_t revPreRaise = overlapBvhVols.revision();
    CHECK(overlapBvhVols.setBodyLevel("phys:ov_255", 310.f));
    const auto raisedHit = overlapBvhVols.surfaceAt(0.f, 290.f, 0.f, 60.f);
    CHECK(raisedHit.insideHoriz && raisedHit.bodyIndex == 255 && std::fabs(raisedHit.surfaceY - 310.f) < 1e-3f);
    CHECK(overlapBvhVols.overlapsChangedAabb(revPreRaise, {-10.f, 10.f, -10.f}, {10.f, 100.f, 10.f}));
  }

  // 1p. PRRT_kwDOVE4YF87KMVA4: diagonal chain of overlapping changing WaterVolumes must NOT
  //     collapse into one bounding square and wake sleeping dry items in off-diagonal corners.
  {
    DynamicWorld dyn(nullptr, makeFlatFloorMesh(0.f, 25000.f));
    std::vector<WaterVolumes::Body> chain;
    std::vector<WaterVolumes::Port> chainSources;
    for(int i = 0; i < 16; ++i) {
      WaterVolumes::Body b;
      b.id           = "phys:diag_" + std::to_string(i);
      b.shape        = WaterVolumes::Shape::Box;
      b.center       = {float(i * 900), 80.f, float(i * 900)};
      b.halfExtents  = {500.f, 100.f, 500.f}; // adjacent along diagonal overlap slightly in AABB
      b.defaultLevel = -25.f;
      b.level        = -25.f;
      b.minLevel     = -50.f;
      b.maxLevel     = 300.f;
      b.persistent   = true;

      WaterVolumes::Port s;
      s.id       = "phys:diag_src_" + std::to_string(i);
      s.bodyId   = b.id;
      s.pos      = b.center;
      s.radius   = 400.f;
      s.rate     = 30.f;
      s.enabled  = false;
      chain.push_back(std::move(b));
      chainSources.push_back(std::move(s));
      }
    dyn.waterVolumes().setBodiesAndPorts(std::move(chain), std::move(chainSources), {});

    const Bounds box = makeWoodBoxBounds(20.f);
    // Dry corner (13500, 0) well inside the transitive bounding square [-500..14000]^2, far off the diagonal
    auto offDiagDry = dyn.addDynamicObj(translateCm(13500.f, 30.f, 0.f), box, asset::MaterialGroup::WOOD);
    // Diagonal crate inside body 5 at (4500, 4500) that will get flooded as diag_5 fills
    auto onDiagCrate = dyn.addDynamicObj(translateCm(4500.f, 40.f, 4500.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600 && (!offDiagDry.isSleeping() || !onDiagCrate.isSleeping()); ++i)
      dyn.tick(17);
    CHECK(offDiagDry.isSleeping());
    CHECK(onDiagCrate.isSleeping());

    for(int i = 0; i < 16; ++i)
      CHECK(dyn.waterVolumes().setSourceState("phys:diag_src_" + std::to_string(i), true,
                                              std::nullopt, std::nullopt, std::nullopt, true));

    // Step enough ticks to fill diag_5 well above the crate bottom (y > 30) while all 16 diagonal bodies change
    for(int i = 0; i < 180; ++i)
      dyn.tick(17);
    CHECK(offDiagDry.isSleeping());
    CHECK(!onDiagCrate.isSleeping());
  }

  // 1q. PRRT_kwDOVE4YF87KMxbl: high-water drain from above geometric top (e.g., box Y=0..200,
  //     maxLevel=2000 drained 1800 -> 100 in one update) must wake sleeping floaters near Y=1790.
  {
    DynamicWorld dyn(nullptr, makeFlatFloorMesh(0.f, 1000.f));
    WaterVolumes::Body boxBasin;
    boxBasin.id           = "phys:tall_drain_box";
    boxBasin.shape        = WaterVolumes::Shape::Box;
    boxBasin.center       = {0.f, 100.f, 0.f}; // floor=0, geometric top=200
    boxBasin.halfExtents  = {200.f, 100.f, 200.f};
    boxBasin.minLevel     = 0.f;
    boxBasin.maxLevel     = 2000.f;
    boxBasin.defaultLevel = 1800.f;
    boxBasin.level        = 1800.f;
    boxBasin.persistent   = true;

    WaterVolumes::Body cylBasin;
    cylBasin.id           = "phys:tall_drain_cyl";
    cylBasin.shape        = WaterVolumes::Shape::Cylinder;
    cylBasin.center       = {600.f, 100.f, 0.f}; // floor=0, geometric top=200
    cylBasin.radius       = 200.f;
    cylBasin.halfHeight   = 100.f;
    cylBasin.minLevel     = 0.f;
    cylBasin.maxLevel     = 2000.f;
    cylBasin.defaultLevel = 1800.f;
    cylBasin.level        = 1800.f;
    cylBasin.persistent   = true;

    dyn.waterVolumes().setBodiesAndPorts({boxBasin, cylBasin}, {}, {});

    const Bounds box = makeWoodBoxBounds(20.f);
    auto boxFloater = dyn.addDynamicObj(translateCm(0.f, 1790.f, 0.f), box, asset::MaterialGroup::WOOD);
    auto cylFloater = dyn.addDynamicObj(translateCm(600.f, 1790.f, 0.f), box, asset::MaterialGroup::WOOD);
    for(int i = 0; i < 600 && (!boxFloater.isSleeping() || !cylFloater.isSleeping()); ++i)
      dyn.tick(17);
    CHECK(boxFloater.isSleeping());
    CHECK(cylFloater.isSleeping());

    const uint64_t preDrainRev = dyn.waterVolumes().revision();
    CHECK(dyn.waterVolumes().setBodyLevel("phys:tall_drain_box", 100.f, true));
    CHECK(dyn.waterVolumes().setBodyLevel("phys:tall_drain_cyl", 100.f, true));
    std::vector<WaterVolumes::ChangedAabb> changed;
    dyn.waterVolumes().collectChangedBoundsSince(preDrainRev, changed);
    CHECK(changed.size() == 2);
    CHECK(changed[0].maxCm.y >= 1800.f - 1e-3f);
    CHECK(changed[1].maxCm.y >= 1800.f - 1e-3f);

    dyn.tick(17);
    CHECK(!boxFloater.isSleeping());
    CHECK(!cylFloater.isSleeping());
    for(int i = 0; i < 120; ++i)
      dyn.tick(17);
    CHECK(boxFloater.position().y < 300.f);
    CHECK(cylFloater.position().y < 300.f);
  }

  std::cout << "PASS: physics WaterVolumes (waterRay, ceiling occlusion, flow, viscosity, sleep wake & sweep)\n";
  }

// ============================================================================
// 2. Default recovery vs persistent overrides
// ============================================================================
void testDefaultRecoveryVsPersistent(const fs::path& tmpRoot) {
  const fs::path modRoot = tmpRoot / "recovery_mod";
  fs::remove_all(modRoot);

  writeTextFile(modRoot / "mod.json", R"({
    "id": "water_rec",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "data": ["data/worlds.json"],
    "scripts": ["scripts/main.luau"]
  })");
  writeTextFile(modRoot / "data" / "worlds.json", R"({
    "worlds": [
      {
        "id": "water_rec:valley",
        "world_file": "REC_VALLEY.ZEN",
        "water": {
          "bodies": [
            {
              "id": "water_rec:basin",
              "shape": "box",
              "center": [0, 100, 0],
              "half_extents": [500, 100, 500],
              "default_level": 20.0,
              "level": 20.0,
              "min_level": 0.0,
              "max_level": 200.0,
              "viscosity": 1.0,
              "recovery_rate": 25.0,
              "persistent": false
            }
          ]
        }
      }
    ]
  })");
  writeTextFile(modRoot / "scripts" / "main.luau", R"(--!strict
events.on("water_rec:set_level", function(p)
  world.transaction(function(tx)
    tx:set_water_level("water_rec:basin", p.level, { persistent = p.persistent })
  end)
end)
)");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadSinglePackage(modRoot, reg, warnings, err));

  modkit::HeadlessWorldAdapter world(reg);
  CHECK(world.setActiveWorld("REC_VALLEY.ZEN"));

  // Transient level mutation recovers smoothly at 25 cm/s without overshoot.
  host.emitEvent(world, modkit::ModEvent{"water_rec:set_level", {{"level", 120.0}, {"persistent", false}}});
  auto st = world.waterBody("water_rec:basin");
  CHECK(st.has_value() && std::fabs(st->level - 120.f) < 1e-3f && !st->persistent);

  world.advanceWorldSim(1000);
  st = world.waterBody("water_rec:basin");
  CHECK(st.has_value() && std::fabs(st->level - 95.f) < 1e-2f);

  world.advanceWorldSim(5000); // 125 cm > remaining 75 cm -> clamps cleanly to default_level = 20.0
  st = world.waterBody("water_rec:basin");
  CHECK(st.has_value() && std::fabs(st->level - 20.f) < 1e-3f);

  // Persistent level mutation holds exact level across advanceWorldSim ticks.
  host.emitEvent(world, modkit::ModEvent{"water_rec:set_level", {{"level", 160.0}, {"persistent", true}}});
  world.advanceWorldSim(5000);
  st = world.waterBody("water_rec:basin");
  CHECK(st.has_value() && st->persistent && std::fabs(st->level - 160.f) < 1e-3f);

  // Verify DynamicWorld::tick also drives recovery vs persistence identically.
  DynamicWorld dyn(nullptr, makeFlatFloorMesh(0.f, 600.f));
  WaterVolumes::Body b;
  b.id           = "dyn:rec";
  b.shape        = WaterVolumes::Shape::Box;
  b.center       = {0.f, 100.f, 0.f};
  b.halfExtents  = {300.f, 100.f, 300.f};
  b.defaultLevel = 20.f;
  b.level        = 70.f;
  b.minLevel     = 0.f;
  b.maxLevel     = 200.f;
  b.recoveryRate = 25.f;
  b.persistent   = false;
  dyn.waterVolumes().setBodiesAndPorts({b}, {}, {});
  dyn.tick(1000);
  CHECK(std::fabs(dyn.waterVolumes().findBody("dyn:rec")->level - 45.f) < 1e-2f);
  dyn.tick(2000);
  CHECK(std::fabs(dyn.waterVolumes().findBody("dyn:rec")->level - 20.f) < 1e-2f);

  CHECK(dyn.waterVolumes().setBodyLevel("dyn:rec", 150.f, true));
  dyn.tick(3000);
  CHECK(std::fabs(dyn.waterVolumes().findBody("dyn:rec")->level - 150.f) < 1e-2f);

  std::cout << "PASS: default_level recovery vs persistent overrides\n";
  }

// ============================================================================
// 3. Save/Load & World Transitions (HeadlessWorldAdapter + SaveArchive::Current == 65)
// ============================================================================
void testSaveLoadAndWorldTransitions(const fs::path& tmpRoot) {
  CHECK(SaveArchive::Current == 65);

  const fs::path modsDir = tmpRoot / "persist_mods";
  const fs::path modDir  = modsDir / "water_persist";
  fs::remove_all(modsDir);

  writeTextFile(modDir / "mod.json", R"({
    "id": "water_persist",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "state_schema": 1,
    "data": ["data/worlds.json"],
    "scripts": ["scripts/main.luau"]
  })");
  writeTextFile(modDir / "data" / "worlds.json", R"({
    "worlds": [
      {
        "id": "water_persist:world_a",
        "world_file": "WORLD_A.ZEN",
        "water": {
          "bodies": [
            {
              "id": "water_persist:a_reset_target",
              "shape": "box",
              "center": [0, 100, 0],
              "half_extents": [400, 100, 400],
              "default_level": 10.0,
              "min_level": 0.0,
              "max_level": 200.0,
              "viscosity": 1.0,
              "recovery_rate": 20.0
            },
            {
              "id": "water_persist:a_transient",
              "shape": "box",
              "center": [1000, 100, 0],
              "half_extents": [200, 100, 200],
              "default_level": 30.0,
              "min_level": 0.0,
              "max_level": 200.0,
              "recovery_rate": 20.0
            },
            {
              "id": "water_persist:a_persistent",
              "shape": "cylinder",
              "center": [-1000, 100, 0],
              "radius": 200.0,
              "half_height": 100.0,
              "default_level": 25.0,
              "min_level": 0.0,
              "max_level": 200.0
            },
            {
              "id": "water_persist:a_reset_then_visc",
              "shape": "box",
              "center": [0, 100, 1200],
              "half_extents": [200, 100, 200],
              "default_level": 15.0,
              "min_level": 0.0,
              "max_level": 200.0,
              "viscosity": 1.0,
              "recovery_rate": 20.0
            }
          ],
          "sources": [
            {
              "id": "water_persist:src_a",
              "body_id": "water_persist:a_persistent",
              "pos": [-1000, 80, 0],
              "radius": 150.0,
              "rate": 50.0,
              "enabled": false
            }
          ]
        }
      },
      {
        "id": "water_persist:world_b",
        "world_file": "WORLD_B.ZEN",
        "water": {
          "bodies": [
            {
              "id": "water_persist:b_cross",
              "shape": "box",
              "center": [0, 100, 0],
              "half_extents": [300, 100, 300],
              "default_level": 25.0,
              "min_level": 0.0,
              "max_level": 200.0
            },
            {
              "id": "water_persist:b_transient",
              "shape": "sphere",
              "center": [1000, 100, 0],
              "radius": 100.0,
              "default_level": 40.0,
              "min_level": 0.0,
              "max_level": 200.0
            }
          ],
          "sinks": [
            {
              "id": "water_persist:sink_b",
              "body_id": "water_persist:b_cross",
              "pos": [0, 50, 100],
              "radius": 150.0,
              "rate": 20.0,
              "enabled": false
            }
          ]
        }
      }
    ]
  })");
  writeTextFile(modDir / "scripts" / "main.luau", R"(--!strict
events.on("water_persist:phase_a", function()
  local ok: boolean, err: string? = world.transaction(function(tx)
    tx:set_water_level("water_persist:a_reset_target", 150, { persistent = true })
    tx:set_water_viscosity("water_persist:a_reset_target", 3.5, { persistent = true })
    tx:set_water_level("water_persist:a_transient", 95, { persistent = false })
    tx:set_water_level("water_persist:a_persistent", 140, { persistent = true })
    tx:set_water_flow("water_persist:a_persistent", { x = 15, y = 0, z = 120 }, { persistent = true })
    tx:set_water_level("water_persist:a_reset_then_visc", 165, { persistent = true })
    tx:set_water_source("water_persist:src_a", { enabled = true, rate = 75, persistent = true })

    -- Cross-world persistent mutation targeting World B before we ever visit B.
    tx:set_water_level("water_persist:b_cross", 175, { persistent = true, world = "WORLD_B.ZEN" })
    tx:set_water_sink("water_persist:sink_b", { enabled = true, rate = 45, persistent = true, world = "WORLD_B.ZEN" })
  end)
  state.set("phase_a_ok", ok)
  if err ~= nil then state.set("phase_a_err", err) end
end)

events.on("water_persist:phase_b", function()
  local ok: boolean, err: string? = world.transaction(function(tx)
    tx:set_water_level("water_persist:b_transient", 85, { persistent = false })
    -- Cross-world reset tombstone targeting previously visited & parked World A.
    tx:reset_water_body("water_persist:a_reset_target", "WORLD_A.ZEN")
    -- Reset followed by viscosity override on inactive World A must preserve level reset to default_level.
    tx:reset_water_body("water_persist:a_reset_then_visc", "WORLD_A.ZEN")
    tx:set_water_viscosity("water_persist:a_reset_then_visc", 4.5, { persistent = true, world = "WORLD_A.ZEN" })
  end)
  state.set("phase_b_ok", ok)
  if err ~= nil then state.set("phase_b_err", err) end
end)

events.on("water_persist:phase_a_reset_level", function()
  local ok: boolean, err: string? = world.transaction(function(tx)
    tx:set_water_viscosity("water_persist:a_reset_then_visc", 4.5, { persistent = true })
    tx:set_water_flow("water_persist:a_reset_then_visc", { x = 120, y = 0, z = 0 }, { persistent = true })
  end)
  state.set("phase_a2_ok", ok)
  if err ~= nil then state.set("phase_a2_err", err) end
end)

events.on("water_persist:phase_b_reset_level", function()
  local ok: boolean, err: string? = world.transaction(function(tx)
    tx:reset_water_body("water_persist:a_reset_then_visc", "WORLD_A.ZEN")
    tx:set_water_level("water_persist:a_reset_then_visc", 140.0, { persistent = true, world = "WORLD_A.ZEN" })
  end)
  state.set("phase_b2_ok", ok)
  if err ~= nil then state.set("phase_b2_err", err) end
end)
)");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadFromDirectory(modsDir, reg, warnings, err));

  modkit::HeadlessWorldAdapter world(reg);
  CHECK(world.setActiveWorld("WORLD_A.ZEN"));
  host.emitEvent(world, modkit::ModEvent{"water_persist:phase_a", {}});
  CHECK(host.stateStore().get("water_persist", "phase_a_ok") == modkit::ItemPropValue(true));

  // Switch A -> B: World B immediately receives cross-world persistent overrides.
  CHECK(world.setActiveWorld("WORLD_B.ZEN"));
  {
    const auto bCross = world.waterBody("water_persist:b_cross");
    const auto sinkB  = world.waterSink("water_persist:sink_b");
    CHECK(bCross.has_value() && bCross->persistent && std::fabs(bCross->level - 175.f) < 1e-3f);
    CHECK(sinkB.has_value() && sinkB->enabled && sinkB->persistent && std::fabs(sinkB->rate - 45.f) < 1e-3f);
  }

  host.emitEvent(world, modkit::ModEvent{"water_persist:phase_b", {}});
  CHECK(host.stateStore().get("water_persist", "phase_b_ok") == modkit::ItemPropValue(true));

  // Switch B -> A live: reset tombstone overrides parked snapshot on a_reset_target,
  // transient a_transient reverts to default_level, and a_persistent + src_a stay persisted.
  CHECK(world.setActiveWorld("WORLD_A.ZEN"));
  {
    const auto aReset = world.waterBody("water_persist:a_reset_target");
    const auto aTrans = world.waterBody("water_persist:a_transient");
    const auto aPers  = world.waterBody("water_persist:a_persistent");
    const auto aRtv   = world.waterBody("water_persist:a_reset_then_visc");
    const auto srcA   = world.waterSource("water_persist:src_a");
    CHECK(aReset.has_value() && !aReset->persistent && std::fabs(aReset->level - 10.f) < 1e-3f);
    CHECK(aReset.has_value() && std::fabs(aReset->viscosity - 1.0f) < 1e-3f);
    CHECK(aTrans.has_value() && !aTrans->persistent && std::fabs(aTrans->level - 30.f) < 1e-3f);
    CHECK(aPers.has_value() && aPers->persistent && std::fabs(aPers->level - 140.f) < 1e-3f);
    CHECK(aPers.has_value() && std::fabs(aPers->flow.z - 120.f) < 1e-3f);
    CHECK(aRtv.has_value() && aRtv->persistent && std::fabs(aRtv->level - 15.f) < 1e-3f &&
          std::fabs(aRtv->viscosity - 4.5f) < 1e-3f);
    CHECK(srcA.has_value() && srcA->enabled && srcA->persistent && std::fabs(srcA->rate - 75.f) < 1e-3f);
  }

  // Re-test A -> B -> Save -> Load into fresh Host + HeadlessWorldAdapter.
  CHECK(world.setActiveWorld("WORLD_B.ZEN"));
  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize fout(writer);
    host.save(fout);
    world.saveWaterSnapshot(fout);
  }
  CHECK(!saveBytes.empty());

  modkit::ContentRegistry reg2;
  modkit::ModHost host2;
  CHECK(host2.loadFromDirectory(modsDir, reg2, warnings, err));
  modkit::HeadlessWorldAdapter world2(reg2);
  CHECK(world2.setActiveWorld("WORLD_B.ZEN"));
  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    std::unordered_map<uint32_t, uint32_t> itemRemap, npcRemap;
    std::vector<std::string> missing;
    CHECK(host2.load(fin, itemRemap, npcRemap, missing, err));
    CHECK(world2.loadWaterSnapshot(fin));
  }

  {
    const auto bCross = world2.waterBody("water_persist:b_cross");
    const auto bTrans = world2.waterBody("water_persist:b_transient");
    const auto sinkB  = world2.waterSink("water_persist:sink_b");
    CHECK(bCross.has_value() && bCross->persistent && std::fabs(bCross->level - 175.f) < 1e-3f);
    CHECK(bTrans.has_value() && !bTrans->persistent && std::fabs(bTrans->level - 40.f) < 1e-3f);
    CHECK(sinkB.has_value() && sinkB->enabled && sinkB->persistent && std::fabs(sinkB->rate - 45.f) < 1e-3f);
  }
  CHECK(world2.setActiveWorld("WORLD_A.ZEN"));
  {
    const auto aReset = world2.waterBody("water_persist:a_reset_target");
    const auto aPers  = world2.waterBody("water_persist:a_persistent");
    const auto aRtv   = world2.waterBody("water_persist:a_reset_then_visc");
    const auto srcA   = world2.waterSource("water_persist:src_a");
    CHECK(aReset.has_value() && !aReset->persistent && std::fabs(aReset->level - 10.f) < 1e-3f);
    CHECK(aPers.has_value() && aPers->persistent && std::fabs(aPers->level - 140.f) < 1e-3f);
    CHECK(aRtv.has_value() && aRtv->persistent && std::fabs(aRtv->level - 15.f) < 1e-3f &&
          std::fabs(aRtv->viscosity - 4.5f) < 1e-3f);
    CHECK(srcA.has_value() && srcA->enabled && srcA->persistent && std::fabs(srcA->rate - 75.f) < 1e-3f);
  }

  // Legacy archive without worlds/*/water-state or game/water-overrides loads cleanly.
  std::vector<uint8_t> legacyBytes;
  {
    Tempest::MemWriter writer(legacyBytes);
    Serialize fout(writer);
    fout.setEntry("legacy/marker");
    fout.write(uint32_t(42));
  }
  modkit::HeadlessWorldAdapter world3(reg2);
  CHECK(world3.setActiveWorld("WORLD_A.ZEN"));
  {
    Tempest::MemReader reader(legacyBytes);
    Serialize fin(reader);
    CHECK(world3.loadWaterSnapshot(fin));
    const auto aPers = world3.waterBody("water_persist:a_persistent");
    CHECK(aPers.has_value() && std::fabs(aPers->level - 25.f) < 1e-3f && !aPers->persistent);
  }

  // PRRT_kwDOVE4YF87KHbMH: reject crafted saves with oversized water override/state counts before reserve.
  {
    std::vector<uint8_t> badWorldState;
    {
      Tempest::MemWriter writer(badWorldState);
      Serialize fout(writer);
      fout.setEntry("worlds/WORLD_A.ZEN/water-state");
      fout.write(uint32_t(0x31545757u), uint16_t(1u), std::string("WORLD_A.ZEN"), uint32_t(1000000u));
    }
    Tempest::MemReader r1(badWorldState);
    Serialize fin1(r1);
    CHECK(!world3.loadWaterSnapshot(fin1));

    std::vector<uint8_t> badOverridesWorlds;
    {
      Tempest::MemWriter writer(badOverridesWorlds);
      Serialize fout(writer);
      fout.setEntry("game/water-overrides");
      fout.write(uint32_t(0x314F5747u), uint16_t(1u), uint32_t(1000000u));
    }
    Tempest::MemReader r2(badOverridesWorlds);
    Serialize fin2(r2);
    CHECK(!world3.loadWaterSnapshot(fin2));

    std::vector<uint8_t> badOverridesBodies;
    {
      Tempest::MemWriter writer(badOverridesBodies);
      Serialize fout(writer);
      fout.setEntry("game/water-overrides");
      fout.write(uint32_t(0x314F5747u), uint16_t(1u), uint32_t(1u), std::string("WORLD_A"), uint32_t(1000u));
    }
    Tempest::MemReader r3(badOverridesBodies);
    Serialize fin3(r3);
    CHECK(!world3.loadWaterSnapshot(fin3));

    std::vector<uint8_t> badOverridesUnknown;
    {
      Tempest::MemWriter writer(badOverridesUnknown);
      Serialize fout(writer);
      fout.setEntry("game/water-overrides");
      fout.write(uint32_t(0x314F5747u), uint16_t(1u), uint32_t(1u), std::string("UNKNOWN_WORLD"), uint32_t(1u));
    }
    Tempest::MemReader r4(badOverridesUnknown);
    Serialize fin4(r4);
    CHECK(!world3.loadWaterSnapshot(fin4));
  }

  // PRRT_kwDOVE4YF87KI_yt: Removing a body from a later mod update must preserve remaining saved water state.
  {
    const fs::path reducedRoot = tmpRoot / "persist_reduced_mods";
    const fs::path reducedMod  = reducedRoot / "water_persist";
    fs::remove_all(reducedRoot);
    writeTextFile(reducedMod / "mod.json", R"({
      "id": "water_persist",
      "version": "1.1.0",
      "sdk_api": "^4.0",
      "data": ["data/worlds.json"],
      "scripts": []
    })");
    writeTextFile(reducedMod / "data" / "worlds.json", R"({
      "worlds": [
        {
          "id": "water_persist:world_a",
          "world_file": "WORLD_A.ZEN",
          "water": {
            "bodies": [
              { "id": "water_persist:a_persistent", "shape": "box", "center": [2000,100,0], "half_extents": [500,100,500], "default_level": 25, "min_level": 0, "max_level": 200 }
            ],
            "sources": [
              { "id": "water_persist:src_a", "body_id": "water_persist:a_persistent", "pos": [2000,50,0], "radius": 400, "rate": 0, "enabled": false }
            ]
          }
        },
        {
          "id": "water_persist:world_b",
          "world_file": "WORLD_B.ZEN",
          "water": {
            "bodies": [
              { "id": "water_persist:b_cross", "shape": "box", "center": [0,100,0], "half_extents": [500,100,500], "default_level": 20, "min_level": 0, "max_level": 200 }
            ],
            "sinks": [
              { "id": "water_persist:sink_b", "body_id": "water_persist:b_cross", "pos": [0,50,0], "radius": 400, "rate": 0, "enabled": false }
            ]
          }
        }
      ]
    })");
    modkit::ContentRegistry regRed;
    modkit::ModHost hostRed;
    std::vector<std::string> redWarnings;
    std::string redErr;
    CHECK(hostRed.loadFromDirectory(reducedRoot, regRed, redWarnings, redErr));
    modkit::HeadlessWorldAdapter worldRed(regRed);
    CHECK(worldRed.setActiveWorld("WORLD_B.ZEN"));
    {
      Tempest::MemReader reader(saveBytes);
      Serialize fin(reader);
      std::unordered_map<uint32_t, uint32_t> itemRemap, npcRemap;
      std::vector<std::string> missing;
      CHECK(hostRed.load(fin, itemRemap, npcRemap, missing, redErr));
      CHECK(worldRed.loadWaterSnapshot(fin));
    }
    CHECK(worldRed.setActiveWorld("WORLD_A.ZEN"));
    const auto aKeep = worldRed.waterBody("water_persist:a_persistent");
    CHECK(aKeep.has_value() && aKeep->persistent && std::fabs(aKeep->level - 140.f) < 1e-3f);
  }

  // PRRT_kwDOVE4YF87KE0rw: resetting an inactive parked world body followed by persistent set_water_level
  // must clear previously parked viscosity/flow back to data defaults (1.0 and {0, 0, 0}).
  {
    modkit::HeadlessWorldAdapter worldResetLevel(reg);
    CHECK(worldResetLevel.setActiveWorld("WORLD_A.ZEN"));
    host.emitEvent(worldResetLevel, modkit::ModEvent{"water_persist:phase_a_reset_level", {}});
    CHECK(host.stateStore().get("water_persist", "phase_a2_ok") == modkit::ItemPropValue(true));

    CHECK(worldResetLevel.setActiveWorld("WORLD_B.ZEN"));
    host.emitEvent(worldResetLevel, modkit::ModEvent{"water_persist:phase_b_reset_level", {}});
    CHECK(host.stateStore().get("water_persist", "phase_b2_ok") == modkit::ItemPropValue(true));

    CHECK(worldResetLevel.setActiveWorld("WORLD_A.ZEN"));
    const auto aBody = worldResetLevel.waterBody("water_persist:a_reset_then_visc");
    CHECK(aBody.has_value());
    CHECK(aBody->persistent);
    CHECK(std::fabs(aBody->level - 140.f) < 1e-3f);
    CHECK(std::fabs(aBody->viscosity - 1.0f) < 1e-3f);
    CHECK(std::fabs(aBody->flow.x) < 1e-3f && std::fabs(aBody->flow.y) < 1e-3f && std::fabs(aBody->flow.z) < 1e-3f);
  }

  // WorldDefs omitting world_file must keep distinct canonical keys ("ID:NS:WORLD") so setActiveWorld
  // switches between them without colliding or losing persistent overrides.
  {
    modkit::ContentRegistry idReg;
    modkit::WorldDef firstWorld;
    firstWorld.id       = "first:valley";
    firstWorld.ownerMod = "first";
    {
      modkit::WaterBodyDef b;
      b.id              = "first:basin";
      b.shape           = modkit::WaterBodyShape::Box;
      b.center          = {0.f, 100.f, 0.f};
      b.halfExtents     = {200.f, 100.f, 200.f};
      b.minLevel        = 0.f;
      b.maxLevel        = 200.f;
      b.defaultLevel    = 10.f;
      b.level           = 10.f;
      b.hasHalfExtents  = true;
      b.hasMinLevel     = true;
      b.hasMaxLevel     = true;
      b.hasDefaultLevel = true;
      b.hasLevel        = true;
      firstWorld.water.bodies.push_back(std::move(b));
    }

    modkit::WorldDef secondWorld;
    secondWorld.id       = "second:valley";
    secondWorld.ownerMod = "second";
    {
      modkit::WaterBodyDef b;
      b.id              = "second:basin";
      b.shape           = modkit::WaterBodyShape::Box;
      b.center          = {0.f, 100.f, 0.f};
      b.halfExtents     = {200.f, 100.f, 200.f};
      b.minLevel        = 0.f;
      b.maxLevel        = 200.f;
      b.defaultLevel    = 20.f;
      b.level           = 20.f;
      b.hasHalfExtents  = true;
      b.hasMinLevel     = true;
      b.hasMaxLevel     = true;
      b.hasDefaultLevel = true;
      b.hasLevel        = true;
      secondWorld.water.bodies.push_back(std::move(b));
    }

    std::string idErr;
    CHECK(idReg.registerWorld(std::move(firstWorld), idErr));
    CHECK(idReg.registerWorld(std::move(secondWorld), idErr));
    CHECK(idReg.freeze(idErr));

    CHECK(modkit::canonicalWorldKey(idReg, "first:valley") == "ID:FIRST:VALLEY");
    CHECK(modkit::canonicalWorldKey(idReg, "second:valley") == "ID:SECOND:VALLEY");

    modkit::HeadlessWorldAdapter idWorld(idReg);
    CHECK(idWorld.setActiveWorld("first:valley"));
    CHECK(idWorld.activeWorld() == "first:valley");
    {
      modkit::TxWaterOp op;
      op.kind          = modkit::TxWaterOp::Kind::SetLevel;
      op.id            = "first:basin";
      op.hasLevel      = true;
      op.level         = 140.f;
      op.hasPersistent = true;
      op.persistent    = true;
      CHECK(idWorld.applyWaterOp(op, idReg, idErr));
    }
    {
      modkit::TxWaterOp crossOp;
      crossOp.kind          = modkit::TxWaterOp::Kind::SetLevel;
      crossOp.id            = "second:basin";
      crossOp.world         = "second:valley";
      crossOp.hasLevel      = true;
      crossOp.level         = 180.f;
      crossOp.hasPersistent = true;
      crossOp.persistent    = true;
      CHECK(idWorld.applyWaterOp(crossOp, idReg, idErr));
    }

    CHECK(idWorld.setActiveWorld("second:valley"));
    CHECK(idWorld.activeWorld() == "second:valley");
    CHECK(!idWorld.waterBody("first:basin").has_value());
    const auto secondBody = idWorld.waterBody("second:basin");
    CHECK(secondBody.has_value() && std::fabs(secondBody->level - 180.f) < 1e-3f && secondBody->persistent);

    CHECK(idWorld.setActiveWorld("first:valley"));
    CHECK(idWorld.activeWorld() == "first:valley");
    CHECK(!idWorld.waterBody("second:basin").has_value());
    const auto firstBody = idWorld.waterBody("first:basin");
    CHECK(firstBody.has_value() && std::fabs(firstBody->level - 140.f) < 1e-3f && firstBody->persistent);
  }

  std::cout << "PASS: save/load (SaveArchive::Current == 65), world transitions, cross-world overrides & tombstones\n";
  }

// ============================================================================
// 4. Validation errors (data/worlds.json & patches/*.json) report file path + exact field path
// ============================================================================
void testValidationErrorsFileAndField() {
  auto expectLoadFail = [](std::string_view label,
                           std::string_view worldsJson,
                           std::string_view expectedFile,
                           std::string_view expectedField) {
    modkit::ContentRegistry reg;
    std::string err;
    const bool ok = reg.loadDataJson("wval", worldsJson, err, expectedFile);
    CHECK(!ok);
    if(ok || err.find(expectedFile) == std::string::npos || err.find(expectedField) == std::string::npos) {
      std::fprintf(stderr, "Case %.*s: got err='%s', expected file='%.*s' and field='%.*s'\n",
                   int(label.size()), label.data(), err.c_str(),
                   int(expectedFile.size()), expectedFile.data(),
                   int(expectedField.size()), expectedField.data());
      }
    CHECK(err.find(expectedFile) != std::string::npos);
    CHECK(err.find(expectedField) != std::string::npos);
    };

  // Negative viscosity
  expectLoadFail("neg_viscosity", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0, "viscosity": -0.5 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].viscosity");

  // Negative recovery_rate
  expectLoadFail("neg_recovery", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0, "recovery_rate": -1.0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].recovery_rate");

  // radius <= 0
  expectLoadFail("zero_radius", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "sphere", "center": [0,0,0], "radius": 0, "level": 0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].radius");

  // half_height <= 0
  expectLoadFail("zero_half_height", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "cylinder", "center": [0,0,0], "radius": 10, "half_height": -2, "level": 0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].half_height");

  // half_extents <= 0
  expectLoadFail("zero_half_extents", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10, 0, 10], "level": 0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].half_extents");

  // max_level < min_level
  expectLoadFail("max_below_min", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0, "min_level": 50, "max_level": 10 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].max_level");

  // level outside [min_level, max_level]
  expectLoadFail("level_out_of_range", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "default_level": 5, "level": 99, "min_level": 0, "max_level": 20 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].level");

  // Missing half_extents on box
  expectLoadFail("box_missing_half_extents", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "level": 0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].half_extents");

  // Missing radius & half_height on cylinder
  expectLoadFail("cyl_missing_radius", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "cylinder", "center": [0,0,0], "half_height": 10, "level": 0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].radius");

  // Missing radius on sphere
  expectLoadFail("sphere_missing_radius", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "sphere", "center": [0,0,0], "level": 0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].radius");

  // Negative port rate
  expectLoadFail("neg_source_rate", R"({
    "worlds": [{
      "id": "wval:w",
      "water": {
        "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0 }],
        "sources": [{ "id": "wval:s", "body_id": "wval:b", "pos": [0,0,0], "radius": 10, "rate": -3 }]
      }
    }]
  })", "data/worlds.json", "worlds[0].water.sources[0].rate");

  // Dangling body_id
  expectLoadFail("dangling_source_body", R"({
    "worlds": [{
      "id": "wval:w",
      "water": {
        "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0 }],
        "sources": [{ "id": "wval:s", "body_id": "wval:missing", "pos": [0,0,0], "radius": 10, "rate": 5 }]
      }
    }]
  })", "data/worlds.json", "worlds[0].water.sources[0].body_id");

  // Duplicate body id
  expectLoadFail("duplicate_body_id", R"({
    "worlds": [{
      "id": "wval:w",
      "water": {
        "bodies": [
          { "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0 },
          { "id": "wval:b", "shape": "box", "center": [20,0,0], "half_extents": [10,10,10], "level": 0 }
        ]
      }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[1].id");

  // Overlong water body id (> 256 chars)
  {
    const std::string longId = "wval:" + std::string(260, 'a');
    const std::string doc =
        R"({"worlds":[{"id":"wval:w","water":{"bodies":[{"id":")" + longId +
        R"(","shape":"box","center":[0,0,0],"half_extents":[10,10,10],"level":0}]}}]})";
    expectLoadFail("overlong_body_id", doc, "data/worlds.json", "worlds[0].water.bodies[0].id");
  }

  // Excessive flow, rate, and viscosity bounds
  expectLoadFail("excessive_body_flow", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0, "flow": [3e38, 0, 0] }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].flow");

  expectLoadFail("excessive_body_viscosity", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0, "viscosity": 1e5 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].viscosity");

  expectLoadFail("excessive_source_rate", R"({
    "worlds": [{
      "id": "wval:w",
      "water": {
        "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0 }],
        "sources": [{ "id": "wval:s", "body_id": "wval:b", "pos": [0,0,0], "radius": 10, "rate": 3e38 }]
      }
    }]
  })", "data/worlds.json", "worlds[0].water.sources[0].rate");

  expectLoadFail("excessive_source_flow", R"({
    "worlds": [{
      "id": "wval:w",
      "water": {
        "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "level": 0 }],
        "sources": [{ "id": "wval:s", "body_id": "wval:b", "pos": [0,0,0], "radius": 10, "rate": 10, "flow": [3e38, 0, 0] }]
      }
    }]
  })", "data/worlds.json", "worlds[0].water.sources[0].flow");

  // Coordinate and level bounds (<= 1e6 cm)
  expectLoadFail("excessive_body_max_level", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "min_level": 0, "max_level": 1e9, "level": 1e9 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].max_level");

  expectLoadFail("excessive_body_level", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [10,10,10], "min_level": 0, "max_level": 200, "default_level": 0, "level": 1e9 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].level");

  expectLoadFail("excessive_body_center", R"({
    "worlds": [{
      "id": "wval:w",
      "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [1e9,0,0], "half_extents": [10,10,10], "level": 0 }] }
    }]
  })", "data/worlds.json", "worlds[0].water.bodies[0].center");

  // Per-world water count caps (bodies <= 256, sources <= 512, sinks <= 512)
  {
    std::string bodiesJson = R"({"worlds":[{"id":"wval:w","water":{"bodies":[)";
    for(int i = 0; i < 257; ++i) {
      if(i > 0)
        bodiesJson += ",";
      bodiesJson += R"({"id":"wval:b)" + std::to_string(i) +
                    R"(","shape":"box","center":[0,0,0],"half_extents":[10,10,10],"level":0})";
      }
    bodiesJson += R"(]}}]})";
    expectLoadFail("too_many_bodies", bodiesJson, "data/worlds.json", "worlds[0].water.bodies");

    std::string sourcesJson = R"({"worlds":[{"id":"wval:w","water":{"bodies":[{"id":"wval:b","shape":"box","center":[0,0,0],"half_extents":[10,10,10],"level":0}],"sources":[)";
    for(int i = 0; i < 513; ++i) {
      if(i > 0)
        sourcesJson += ",";
      sourcesJson += R"({"id":"wval:s)" + std::to_string(i) +
                     R"(","body_id":"wval:b","pos":[0,0,0],"radius":10,"rate":5})";
      }
    sourcesJson += R"(]}}]})";
    expectLoadFail("too_many_sources", sourcesJson, "data/worlds.json", "worlds[0].water.sources");

    std::string sinksJson = R"({"worlds":[{"id":"wval:w","water":{"bodies":[{"id":"wval:b","shape":"box","center":[0,0,0],"half_extents":[10,10,10],"level":0}],"sinks":[)";
    for(int i = 0; i < 513; ++i) {
      if(i > 0)
        sinksJson += ",";
      sinksJson += R"({"id":"wval:k)" + std::to_string(i) +
                   R"(","body_id":"wval:b","pos":[0,0,0],"radius":10,"rate":5})";
      }
    sinksJson += R"(]}}]})";
    expectLoadFail("too_many_sinks", sinksJson, "data/worlds.json", "worlds[0].water.sinks");
  }

  // Patch validation immediate error (negative viscosity) reports patch file + field
  {
    modkit::ContentRegistry reg;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(reg.loadDataJson("wval", R"({
      "worlds": [{
        "id": "wval:w",
        "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [100,100,100], "level": 0, "min_level": -50, "max_level": 50 }] }
      }]
    })", err, "data/worlds.json"));

    const bool okPatch = reg.applyPatchesJson("wval", R"({
      "patches": [
        { "domain": "worlds", "target": "wval:w", "op": "set", "field": "water.bodies[0].viscosity", "value": -2.0 }
      ]
    })", warnings, err, "patches/bad_water.json");
    CHECK(!okPatch);
    CHECK(err.find("patches/bad_water.json") != std::string::npos);
    CHECK(err.find("water.bodies[0].viscosity") != std::string::npos);
  }

  // Post-patch freeze invalidation (patch sets min_level > max_level -> freeze fails with file + field path)
  {
    modkit::ContentRegistry reg;
    std::vector<std::string> warnings;
    std::string err;
    CHECK(reg.loadDataJson("wval", R"({
      "worlds": [{
        "id": "wval:w",
        "water": { "bodies": [{ "id": "wval:b", "shape": "box", "center": [0,0,0], "half_extents": [100,100,100], "level": 0, "min_level": -50, "max_level": 50 }] }
      }]
    })", err, "data/worlds.json"));

    CHECK(reg.applyPatchesJson("wval", R"({
      "patches": [
        { "domain": "worlds", "target": "wval:w", "op": "set", "field": "water.bodies[0].min_level", "value": 100.0 }
      ]
    })", warnings, err, "patches/break_bounds.json"));

    const bool okFreeze = reg.freeze(err);
    CHECK(!okFreeze);
    CHECK(err.find("data/worlds.json") != std::string::npos);
    CHECK(err.find("worlds[0].water.bodies[0].max_level") != std::string::npos);
  }

  // Per-body water port cap (sources + sinks <= 32 on any single body)
  {
    std::string perBodyJson = R"({"worlds":[{"id":"wval:w","water":{"bodies":[{"id":"wval:b","shape":"box","center":[0,0,0],"half_extents":[10,10,10],"level":0}],"sources":[)";
    for(int i = 0; i < 33; ++i) {
      if(i > 0)
        perBodyJson += ",";
      perBodyJson += R"({"id":"wval:pb)" + std::to_string(i) +
                     R"(","body_id":"wval:b","pos":[0,0,0],"radius":10,"rate":5})";
      }
    perBodyJson += R"(]}}]})";
    expectLoadFail("too_many_ports_per_body", perBodyJson, "data/worlds.json", "worlds[0].water.sources[32].body_id");
  }

  // PRRT_kwDOVE4YF87KLdxV: overlapping water-body depth <= 16 at any 3D point;
  // 17 overlapping bodies fail with file + field, 16 overlapping & 32 vertically disjoint pass.
  {
    auto buildStackedJson = [](int count, float yStride) {
      std::string json = R"({"worlds":[{"id":"wval:w","water":{"bodies":[)";
      for(int i = 0; i < count; ++i) {
        if(i > 0)
          json += ",";
        const float cy = 50.f + float(i) * yStride;
        json += R"({"id":"wval:ov)" + std::to_string(i) +
                R"(","shape":"box","center":[0,)" + std::to_string(cy) +
                R"(,0],"half_extents":[500,50,500],"level":)" + std::to_string(cy) + R"(})";
        }
      json += R"(]}}]})";
      return json;
      };

    expectLoadFail("too_many_overlapping_bodies",
                   buildStackedJson(17, 0.f),
                   "data/worlds.json",
                   "worlds[0].water.bodies[16]");

    modkit::ContentRegistry okOverlapReg;
    std::string err;
    CHECK(okOverlapReg.loadDataJson("wval", buildStackedJson(16, 0.f), err, "data/worlds.json"));
    CHECK(okOverlapReg.freeze(err));

    modkit::ContentRegistry okDisjointYReg;
    CHECK(okDisjointYReg.loadDataJson("wval", buildStackedJson(256, 200.f), err, "data/worlds.json"));
    CHECK(okDisjointYReg.freeze(err));
  }

  std::cout << "PASS: validation errors report both file path and exact field path\n";
  }

// ============================================================================
// 5. Luau API, read-only hook guard, domain reject without fault, and atomic rollback
// ============================================================================
void testLuauApiReadOnlyHookAndRollback(const fs::path& tmpRoot) {
  const fs::path modDir = tmpRoot / "luau_water_mod";
  fs::remove_all(modDir);

  writeTextFile(modDir / "mod.json", R"({
    "id": "wapi",
    "version": "1.0.0",
    "sdk_api": "^4.0",
    "data": ["data/worlds.json"],
    "scripts": ["scripts/main.luau"]
  })");
  writeTextFile(modDir / "data" / "worlds.json", R"({
    "worlds": [
      {
        "id": "wapi:arena",
        "world_file": "ARENA.ZEN",
        "water": {
          "bodies": [
            {
              "id": "wapi:pool",
              "shape": "box",
              "center": [0, 100, 0],
              "half_extents": [200, 100, 200],
              "default_level": 80.0,
              "level": 80.0,
              "min_level": 0.0,
              "max_level": 200.0,
              "viscosity": 1.5,
              "recovery_rate": 25.0,
              "flow": [5, 0, 15]
            }
          ],
          "sources": [
            {
              "id": "wapi:src",
              "body_id": "wapi:pool",
              "pos": [0, 50, -50],
              "radius": 150.0,
              "rate": 20.0,
              "flow": [0, 0, 100],
              "enabled": true
            }
          ],
          "sinks": [
            {
              "id": "wapi:sink",
              "body_id": "wapi:pool",
              "pos": [0, 50, 100],
              "radius": 120.0,
              "rate": 10.0,
              "flow": [0, 0, 50],
              "enabled": false
            }
          ]
        }
      }
    ]
  })");
  writeTextFile(modDir / "scripts" / "main.luau", R"(--!strict
events.on("wapi:inspect_queries", function()
  -- Submerged Vec3 overload
  local sSub: WaterSample = query.water_at({ x = 0, y = 30, z = 0 })
  state.set("sub_flag", sSub.submerged)
  state.set("sub_surface_y", sSub.surface_y or -1)
  state.set("sub_depth", sSub.depth)
  state.set("sub_visc", sSub.viscosity)
  state.set("sub_flow_z", sSub.flow.z)
  state.set("sub_body", sSub.body_id or "")

  -- Above surface (x, y, z) overload
  local sAbove: WaterSample = query.water_at(0, 120, 0)
  state.set("above_flag", sAbove.submerged)
  state.set("above_surface_y", sAbove.surface_y or -1)
  state.set("above_depth", sAbove.depth)

  -- Below floor (floorY = 0)
  local sBelow: WaterSample = query.water_at(0, -25, 0)
  state.set("below_flag", sBelow.submerged)
  state.set("below_has_surface", sBelow.surface_y ~= nil)
  state.set("below_body", sBelow.body_id or "")

  local b = query.water_body("wapi:pool")
  local src = query.water_source("wapi:src")
  local sink = query.water_sink("wapi:sink")
  state.set("body_ok", b ~= nil and b.id == "wapi:pool" and b.shape == "box" and b.level == 80)
  state.set("src_ok", src ~= nil and src.id == "wapi:src" and src.enabled == true)
  state.set("sink_ok", sink ~= nil and sink.id == "wapi:sink" and sink.enabled == false)
end)

events.on("wapi:test_range_reject", function()
  local ok: boolean, err: string? = world.transaction(function(tx)
    tx:set_water_level("wapi:pool", 999.0)
  end)
  state.set("range_ok", ok)
  state.set("range_err", err or "")
end)

events.on("wapi:test_flow_bound_reject", function()
  local ok: boolean, err: string? = world.transaction(function(tx)
    tx:set_water_flow("wapi:pool", { x = 3e38, y = 0, z = 0 })
  end)
  state.set("flow_bound_ok", ok)
  state.set("flow_bound_err", err or "")
end)

events.on("wapi:test_atomic_rollback", function()
  local ok: boolean, err: string? = world.transaction(function(tx)
    tx:set_water_level("wapi:pool", 150.0, { persistent = true })
    tx:set_water_flow("wapi:pool", { x = 99, y = 0, z = 99 }, { persistent = true })
    tx:set_water_viscosity("wapi:pool", 7.0, { persistent = true })
    tx:set_water_source("wapi:src", { enabled = false, rate = 12, persistent = true })
    tx:set_water_sink("wapi:sink", { enabled = true, rate = 33, persistent = true })
    -- Final op fails domain validation -> entire water state must roll back!
    tx:set_water_level("wapi:missing_body", 50.0)
  end)
  state.set("rollback_ok", ok)
  state.set("rollback_err", err or "")
end)

hooks.register("damage.calculate", function(ctx)
  -- Attempt water mutation inside read-only synchronous hook (must be blocked & faulted).
  world.transaction(function(tx)
    tx:set_water_level("wapi:pool", 140.0)
  end)
  return { damage = ctx.base_damage or 25, critical = false }
end)
)");

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadSinglePackage(modDir, reg, warnings, err));

  modkit::HeadlessWorldAdapter world(reg);
  CHECK(world.setActiveWorld("ARENA.ZEN"));
  const auto hero   = world.addActor("PC_HERO", true);
  const auto victim = world.addActor("DUMMY", false);

  // 5a. query.water_at/body/source/sink
  host.emitEvent(world, modkit::ModEvent{"wapi:inspect_queries", {}});
  const auto& st = host.stateStore();
  CHECK(st.get("wapi", "sub_flag") == modkit::ItemPropValue(true));
  CHECK(st.get("wapi", "sub_body") == modkit::ItemPropValue(std::string("wapi:pool")));
  CHECK(std::fabs(getStateNumber(st, "wapi", "sub_surface_y") - 80.0) < 1e-3);
  CHECK(std::fabs(getStateNumber(st, "wapi", "sub_depth") - 50.0) < 1e-3);
  CHECK(std::fabs(getStateNumber(st, "wapi", "sub_visc") - 1.5) < 1e-3);
  CHECK(getStateNumber(st, "wapi", "sub_flow_z") > 60.0);

  CHECK(st.get("wapi", "above_flag") == modkit::ItemPropValue(false));
  CHECK(std::fabs(getStateNumber(st, "wapi", "above_surface_y") - 80.0) < 1e-3);
  CHECK(std::fabs(getStateNumber(st, "wapi", "above_depth") - 0.0) < 1e-3);

  CHECK(st.get("wapi", "below_flag") == modkit::ItemPropValue(false));
  CHECK(st.get("wapi", "below_has_surface") == modkit::ItemPropValue(false));
  CHECK(st.get("wapi", "below_body") == modkit::ItemPropValue(std::string("")));

  CHECK(st.get("wapi", "body_ok") == modkit::ItemPropValue(true));
  CHECK(st.get("wapi", "src_ok") == modkit::ItemPropValue(true));
  CHECK(st.get("wapi", "sink_ok") == modkit::ItemPropValue(true));
  CHECK(host.statuses().size() == 1 && host.statuses()[0].faultCount == 0);

  // 5b. Out-of-range tx:set_water_level rejects with (false, err) and zero script faults.
  host.emitEvent(world, modkit::ModEvent{"wapi:test_range_reject", {}});
  CHECK(st.get("wapi", "range_ok") == modkit::ItemPropValue(false));
  CHECK(!std::get<std::string>(*st.get("wapi", "range_err")).empty());
  CHECK(host.statuses()[0].faultCount == 0);
  CHECK(std::fabs(world.waterBody("wapi:pool")->level - 80.f) < 1e-3f);

  // 5b2. Out-of-range tx:set_water_flow rejects with (false, err) and zero script faults.
  host.emitEvent(world, modkit::ModEvent{"wapi:test_flow_bound_reject", {}});
  CHECK(st.get("wapi", "flow_bound_ok") == modkit::ItemPropValue(false));
  CHECK(!std::get<std::string>(*st.get("wapi", "flow_bound_err")).empty());
  CHECK(host.statuses()[0].faultCount == 0);
  CHECK(std::fabs(world.waterBody("wapi:pool")->flow.x - 5.f) < 1e-3f);

  // 5c. Atomic rollback on multi-op failure leaves all water bodies/ports untouched.
  host.emitEvent(world, modkit::ModEvent{"wapi:test_atomic_rollback", {}});
  CHECK(st.get("wapi", "rollback_ok") == modkit::ItemPropValue(false));
  CHECK(!std::get<std::string>(*st.get("wapi", "rollback_err")).empty());
  {
    const auto pool = world.waterBody("wapi:pool");
    const auto src  = world.waterSource("wapi:src");
    const auto sink = world.waterSink("wapi:sink");
    CHECK(pool.has_value() && std::fabs(pool->level - 80.f) < 1e-3f && !pool->persistent);
    CHECK(pool.has_value() && std::fabs(pool->viscosity - 1.5f) < 1e-3f && std::fabs(pool->flow.z - 15.f) < 1e-3f);
    CHECK(src.has_value() && src->enabled && !src->persistent && std::fabs(src->rate - 20.f) < 1e-3f);
    CHECK(sink.has_value() && !sink->enabled && !sink->persistent && std::fabs(sink->rate - 10.f) < 1e-3f);
  }

  // 5d. Read-only hook blocks water mutation and increments fault count.
  modkit::DamageHookInput dmgIn;
  dmgIn.attacker   = hero;
  dmgIn.victim     = victim;
  dmgIn.kind       = "melee";
  dmgIn.baseDamage = 25;
  (void)host.evaluateDamageCalculate(world, dmgIn);
  CHECK(host.statuses()[0].faultCount >= 1);
  CHECK(std::fabs(world.waterBody("wapi:pool")->level - 80.f) < 1e-3f);

  std::cout << "PASS: Luau API, range reject without fault, read-only hook guard & atomic rollback\n";
  }

// ============================================================================
// 6. Example package `mods/examples/sluice_gate_demo` execution via ModHost + HeadlessWorldAdapter
// ============================================================================
void testSluiceGateDemoPackage() {
  const fs::path repoRoot(MODKIT_REPO_ROOT);
  const fs::path pkgDir = repoRoot / "mods" / "examples" / "sluice_gate_demo";

  modkit::ContentRegistry reg;
  modkit::ModHost host;
  std::vector<std::string> warnings;
  std::string err;
  CHECK(host.loadSinglePackage(pkgDir, reg, warnings, err));
  if(!err.empty())
    std::fprintf(stderr, "sluice_gate_demo loadSinglePackage err: %s\n", err.c_str());

  modkit::HeadlessWorldAdapter world(reg);
  CHECK(world.setActiveWorld("SLUICE_VALLEY.ZEN"));
  const auto hero = world.addActor("PC_HERO", true);

  // Initial dry state at passage probe [0, 35, 200] (body default_level = 15.0)
  {
    const auto initBody = world.waterBody("sluice_demo:canal_basin");
    const auto initSample = world.waterAt(0.f, 35.f, 200.f);
    CHECK(initBody.has_value() && std::fabs(initBody->level - 15.f) < 1e-3f && !initBody->persistent);
    CHECK(!initSample.submerged);
  }

  // Fire open sluice trigger via ModHost::evaluateTriggerFire
  modkit::TriggerFireHookInput openIn;
  openIn.hero      = hero;
  openIn.triggerId = "sluice_demo:open_sluice_trigger";
  openIn.handler   = "open_sluice_trigger";
  openIn.world     = "SLUICE_VALLEY.ZEN";
  const auto openRes = host.evaluateTriggerFire(world, openIn);
  CHECK(openRes.handled);

  {
    const auto openBody   = world.waterBody("sluice_demo:canal_basin");
    const auto openInflow = world.waterSource("sluice_demo:upper_inflow");
    const auto openSample = world.waterAt(0.f, 35.f, 200.f);
    CHECK(openBody.has_value() && openBody->persistent && std::fabs(openBody->level - 180.f) < 1e-3f);
    CHECK(openInflow.has_value() && openInflow->enabled && openInflow->persistent);
    CHECK(openSample.submerged);
    CHECK(openSample.depth > 140.f);
    CHECK(openSample.flow.z > 0.f);
    CHECK(host.stateStore().get("sluice_demo", "sluice_opened") == modkit::ItemPropValue(true));
    bool sawFloodLog = false;
    for(const auto& line : host.logs()) {
      if(line.find("sluice_demo: passage flooded") != std::string::npos)
        sawFloodLog = true;
      }
    CHECK(sawFloodLog);
  }

  // Fire reset sluice trigger and step advanceWorldSim -> relaxes back to default_level = 15.0
  modkit::TriggerFireHookInput resetIn;
  resetIn.hero      = hero;
  resetIn.triggerId = "sluice_demo:reset_sluice_trigger";
  resetIn.handler   = "reset_sluice_trigger";
  resetIn.world     = "SLUICE_VALLEY.ZEN";
  const auto resetRes = host.evaluateTriggerFire(world, resetIn);
  CHECK(resetRes.handled);
  CHECK(host.stateStore().get("sluice_demo", "sluice_opened") == modkit::ItemPropValue(false));

  world.advanceWorldSim(10000); // 10 s * 25 cm/s = 250 cm > 165 cm drop -> settles at 15.0
  {
    const auto resetBody   = world.waterBody("sluice_demo:canal_basin");
    const auto resetSample = world.waterAt(0.f, 35.f, 200.f);
    CHECK(resetBody.has_value() && !resetBody->persistent && std::fabs(resetBody->level - 15.f) < 1e-3f);
    CHECK(!resetSample.submerged);
  }

  std::cout << "PASS: mods/examples/sluice_gate_demo end-to-end execution\n";
  }

// ============================================================================
// 7. Real GameSession + World + MoveAlgo calm-water viscosity + Save/Load persistence
// ============================================================================
void testRealWorldGameSessionAndMoveAlgo(const fs::path& tmpRoot) {
  const fs::path repoRoot   = fs::path(MODKIT_REPO_ROOT);
  const fs::path engineCore = repoRoot / "assets" / "engine-core";
  const fs::path gameDir    = tmpRoot / "real_water_game";
  std::error_code ec;
  fs::remove_all(gameDir, ec);
  fs::create_directories(gameDir);

  fs::copy(repoRoot / "mods" / "examples" / "empty_game", gameDir,
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);

  const fs::path worldADir = gameDir / "content" / "worlds" / "world_a";
  const fs::path worldBDir = gameDir / "content" / "worlds" / "world_b";
  CHECK(!writeWorldChunks(makeFlatFloorMesh(0.f, 6400.f, "WORLD_A.ZEN"),
                          WorldChunkSource{"WORLD_A.ZEN", 0, 0}, worldADir, 6400).chunks.empty());
  CHECK(!writeWorldChunks(makeFlatFloorMesh(0.f, 6400.f, "WORLD_B.ZEN"),
                          WorldChunkSource{"WORLD_B.ZEN", 0, 0}, worldBDir, 6400).chunks.empty());

  writeTextFile(gameDir / "mod.json", R"({
    "id": "empty_game",
    "version": "0.1.0",
    "kind": "game",
    "title": "Water Contract Game",
    "sdk_api": "^4.0",
    "state_schema": 1,
    "game": {
      "title": "Water Contract Game",
      "entry_world": "world_a.zen",
      "start_waypoint": "START",
      "player_archetype": "PC_HERO"
    },
    "data": ["data/items.json", "data/worlds.json"],
    "patches": []
  })");

  writeTextFile(gameDir / "data" / "worlds.json", R"({
    "worlds": [
      {
        "id": "empty_game:world_a",
        "world_file": "WORLD_A.ZEN",
        "start_waypoint": "START",
        "start_point": [0, 0, 0],
        "waypoints": [{ "name": "START", "pos": [0, 0, 0], "dir": [0, 0, 1] }],
        "water": {
          "bodies": [
            {
              "id": "empty_game:basin_a",
              "shape": "box",
              "center": [0, 100, 0],
              "half_extents": [4000, 100, 4000],
              "default_level": 85.0,
              "level": 85.0,
              "min_level": 0.0,
              "max_level": 200.0,
              "viscosity": 1.0,
              "recovery_rate": 25.0,
              "flow": [0, 0, 0],
              "persistent": false
            }
          ]
        }
      },
      {
        "id": "empty_game:world_b",
        "world_file": "WORLD_B.ZEN",
        "start_waypoint": "START",
        "start_point": [0, 0, 0],
        "waypoints": [{ "name": "START", "pos": [0, 0, 0], "dir": [0, 0, 1] }],
        "water": {
          "bodies": [
            {
              "id": "empty_game:basin_b",
              "shape": "box",
              "center": [0, 100, 0],
              "half_extents": [4000, 100, 4000],
              "default_level": 20.0,
              "level": 20.0,
              "min_level": 0.0,
              "max_level": 200.0,
              "viscosity": 1.0,
              "recovery_rate": 25.0
            }
          ]
        }
      }
    ]
  })");

  const std::string gameArg = gameDir.string();
  const std::string coreArg = engineCore.string();
  const char* argv[] = {
    "gothic-modkit-water-contract",
    "--game", gameArg.c_str(),
    "--engine-core", coreArg.c_str(),
    "-nomenu",
    "-nointro",
    };

  CommandLine cmd(int(sizeof(argv) / sizeof(argv[0])), argv);
  CHECK(cmd.isStandaloneGame());

  Resources resources;
  Gothic gothic;
  gothic.setupGlobalScripts();
  CHECK(Resources::hasWorld("world_a.zen"));
  CHECK(Resources::hasWorld("world_b.zen"));

  auto session = std::make_unique<GameSession>("world_a.zen", gothic.createStandaloneRules());
  CHECK(session->world() != nullptr && session->player() != nullptr);
  auto* world  = session->world();
  auto* player = session->player();

  // MoveAlgo calm-water viscosity check (level = 85 cm -> InWater wading, flow = {0,0,0}):
  // viscosity = 6.0 must slow horizontal progress vs viscosity = 1.0.
  for(int i = 0; i < 6; ++i) {
    player->setAnim(Npc::Anim::Move);
    session->tick(16);
    }
  CHECK(player->isInWater());

  const auto start1 = player->position();
  for(int i = 0; i < 30; ++i) {
    player->setAnim(Npc::Anim::Move);
    session->tick(16);
    }
  const auto end1 = player->position();
  const float distVisc1 = std::hypot(end1.x - start1.x, end1.z - start1.z);

  player->setPosition(0.f, 0.f, 0.f);
  CHECK(world->physic()->waterVolumes().setBodyViscosity("empty_game:basin_a", 6.0f, false));
  for(int i = 0; i < 6; ++i) {
    player->setAnim(Npc::Anim::Move);
    session->tick(16);
    }
  const auto start6 = player->position();
  for(int i = 0; i < 30; ++i) {
    player->setAnim(Npc::Anim::Move);
    session->tick(16);
    }
  const auto end6 = player->position();
  const float distVisc6 = std::hypot(end6.x - start6.x, end6.z - start6.z);

  CHECK(distVisc1 > 10.f);
  CHECK(distVisc6 > 1.f);
  CHECK(distVisc6 < distVisc1 * 0.70f);

  // waterRevision invalidates when waterVolumes level changes around an NPC.
  const uint32_t revBefore = world->physic()->waterRevision(player->position());
  CHECK(world->physic()->waterVolumes().setBodyLevel("empty_game:basin_a", 150.f, true));
  const uint32_t revAfter = world->physic()->waterRevision(player->position());
  CHECK(revAfter != revBefore);

  // RealWorldAdapter + GameSession Save/Load persistence ("worlds/<w>/water-state" & "game/water-overrides")
  modkit::RealWorldAdapter realAdapter(*world);
  {
    modkit::TxPlan plan("empty_game");
    plan.addSetWaterLevel("empty_game:basin_a", 160.f, true, std::nullopt);
    plan.addSetWaterLevel("empty_game:basin_b", 175.f, true, std::string("WORLD_B.ZEN"));
    std::vector<modkit::ModEvent> events;
    std::vector<modkit::ItemUid>  uids;
    std::string txErr;
    CHECK(plan.commit(realAdapter, session->contentRegistry(), session->modHost().stateStore(), events, uids, txErr));
  }

  std::vector<uint8_t> saveBytes;
  {
    Tempest::MemWriter writer(saveBytes);
    Serialize fout(writer);
    Tempest::Pixmap emptyThumb;
    session->save(fout, "Water Contract Save", emptyThumb);
  }
  CHECK(!saveBytes.empty());
  session.reset();

  {
    Tempest::MemReader reader(saveBytes);
    Serialize fin(reader);
    auto reloaded = std::make_unique<GameSession>(fin, gothic.createStandaloneRules());
    CHECK(reloaded->world() != nullptr && reloaded->world()->physic() != nullptr);
    const auto* bA = reloaded->world()->physic()->waterVolumes().findBody("empty_game:basin_a");
    CHECK(bA != nullptr && bA->persistent && std::fabs(bA->level - 160.f) < 1e-3f);
    const auto* ovB = reloaded->findWaterOverrides("WORLD_B.ZEN");
    CHECK(ovB != nullptr && ovB->bodies.size() == 1 && ovB->bodies[0].id == "empty_game:basin_b" &&
          ovB->bodies[0].persistent && std::fabs(ovB->bodies[0].level - 175.f) < 1e-3f);
  }

  std::cout << "PASS: GameSession + World + MoveAlgo calm-water viscosity + Save/Load persistence\n";
  }

} // namespace

int main() {
  const fs::path tmpRoot = fs::temp_directory_path() / "gothic_modkit_water_contract";
  std::error_code ec;
  fs::remove_all(tmpRoot, ec);
  fs::create_directories(tmpRoot, ec);

  try {
    testPhysicsWaterVolumes();
    testDefaultRecoveryVsPersistent(tmpRoot);
    testSaveLoadAndWorldTransitions(tmpRoot);
    testValidationErrorsFileAndField();
    testLuauApiReadOnlyHookAndRollback(tmpRoot);
    testSluiceGateDemoPackage();
    testRealWorldGameSessionAndMoveAlgo(tmpRoot);
    }
  catch(const std::exception& ex) {
    std::fprintf(stderr, "UNHANDLED EXCEPTION: %s\n", ex.what());
    fs::remove_all(tmpRoot, ec);
    return 1;
    }

  fs::remove_all(tmpRoot, ec);
  if(gFailures != 0) {
    std::fprintf(stderr, "gothic-modkit-water-contract: %d failure(s)\n", gFailures);
    return 1;
    }
  std::cout << "ALL MODKIT WATER CONTRACT CHECKS PASSED\n";
  return 0;
  }
