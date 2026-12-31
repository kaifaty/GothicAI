#pragma once

#include "collisionworld.h"
#include "staticcollision.h"
#include "terrainwindow.h"
#include "terrainobjects.h"
#include "worldcollisionpages.h"

#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <future>
#include <mutex>
#include <set>

class DynamicWorld;
struct ChunkTable;

// A query may see more terrain than the solver. No terrain body is created
// for a query. Only preparation and explicit navigation export may read pages.
class TerrainQueries final {
  public:
    struct Peer {
      CollisionPages pages;
      Tempest::Vec3 shift;
      };
    static CollisionPages openPages(const ChunkTable& chunks,bool clothBundle);
    // Keep the canonical surface through placement, way heights and save restore.
    static void startGame(DynamicWorld& world,const ChunkTable& chunks,bool clothBundle,bool required,std::string& probeInput,
                          std::span<Peer> peers={});
    bool fromNeighbour(uint32_t face) const { return pages->fromNeighbour(face); }
    bool neighbourCovers(float x,float z) const { return pages->neighbourCovers(x,z); }
    bool starting() const { return bootstrap; }
    static size_t rayBytes(const PhysicVbo& mesh);
    static void reportStartup(DynamicWorld& scene);
    static std::unique_ptr<DynamicWorld> createMoving(std::shared_ptr<const CollisionPages> pages,
                                                      TerrainWindow::Limits limits,TerrainWindow::Read read={},
                                                      const asset::WorldMesh* cloth=nullptr,PhysicsHost* host=nullptr);
    TerrainWindow* window() const { return moving.get(); }
    TerrainObjects* objects() const { return placements.get(); }
    void syncCloth();
    static std::unique_ptr<DynamicWorld> createBench(PhysicsHost& host,const ChunkTable& chunks,bool clothBundle,
                                                    const asset::WorldMesh& cloth,const char* cell,std::string& probeInput);
    static std::unique_ptr<DynamicWorld> create(PhysicsHost* host,std::shared_ptr<const CollisionPages> pages,
                                               std::span<const ChunkId> active,const asset::WorldMesh* cloth=nullptr,
                                               StaticCollision::Cache cache={});
    bool ready(const Tempest::Vec3& a,const Tempest::Vec3& b,float marginCm=0) const;
    bool complete() const { return loaded.size()==pages->blocks().size(); }
    void requestBounds(const CollisionWorld::CollisionBody& body,float marginCm) const;
    void requireReady(const Tempest::Vec3& a,const Tempest::Vec3& b,float marginCm=0,
                      PhysicsDemand::Site site=PhysicsDemand::Site::current()) const;
    // Explicit load boundaries only, with no readers in flight.
    void preparePending();
    void prepareAll();
    void finishBench();
    // At a tick boundary, publish a finished batch or start the next one.
    void servicePending();
    std::string_view validateSectorName(std::string_view name) const;
    const CollisionPages::Digest& identity() const { return pages->identity(); }

    using Body = CollisionWorld::CollisionBody;
    using Surface=TerrainObjects::Surface;
    const Surface& land() const { return ground; }
    const Surface& water() const { return liquid; }
    bool local(const Body* body) const;
    uint32_t sourceTriangle(const Body* body,uint32_t localFace) const;
    void exclude(JPH::IgnoreMultipleBodiesFilter& filter) const;
    void exportShapes(const std::function<void(const JPH::TransformedShape&,uint8_t)>& visit) const;

  private:
    friend class TerrainWindow;
    bool publishingAllowed() const;
    void replaceSurfaces(JPH::ShapeRefC land,const PhysicVbo* mesh,JPH::ShapeRefC water,const PhysicVbo* wet,
                         const PhysicVbo* cloth);
    void refreshObstacles(bool reset=false);
    void publishObjects(std::span<const TerrainRange> ranges,const std::function<void()>& commit);
    TerrainQueries(CollisionWorld& owner,std::shared_ptr<const CollisionPages> source,bool split,
                   StaticCollision::Cache cache);
    std::unique_ptr<StaticCollision> build(const std::vector<uint32_t>& ids) const;
    void publish(const StaticCollision& view);
    std::vector<uint32_t> pending() const;
    void install(std::vector<uint32_t> ids,std::unique_ptr<StaticCollision> next);

    CollisionWorld& owner;
    std::shared_ptr<const CollisionPages> pages;
    StaticCollision::Cache cache;
    void releaseStartup();
    bool bootstrap=false;
    bool split;
    std::set<std::string,std::less<>> sectors;
    ChunkId benchCenter{};
    Body* localLand=nullptr;
    const Body* localWater=nullptr;
    Surface ground, liquid;
    std::unique_ptr<StaticCollision> prepared;
    std::vector<uint32_t> loaded;
    mutable std::mutex requests;
    mutable std::set<uint32_t> missing;
    std::vector<uint32_t> inFlight;
    std::future<std::unique_ptr<StaticCollision>> job;
    std::unique_ptr<TerrainWindow> moving;
    std::unique_ptr<TerrainObjects> placements;
    DynamicWorld* scene=nullptr;
    const PhysicVbo* fallback=nullptr;
    std::unique_ptr<Body> streamedLand,streamedWater,streamedCloth;
  };
