#pragma once

#include "collisionworld.h"
#include "worldchunkmanifest.h"

#include <Jolt/Physics/Collision/TransformedShape.h>
#include <functional>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

struct StaticShape;
namespace WorldEntities { class ComponentQueue; }

struct TerrainRange {
  ChunkId lo,hi;
  bool operator==(const TerrainRange&) const = default;
  bool overlaps(ChunkId a,ChunkId b) const {
    return lo.x<=b.x && lo.z<=b.z && hi.x>=a.x && hi.z>=a.z;
    }
  static bool overlapsAny(std::span<const TerrainRange> ranges,ChunkId a,ChunkId b) {
    for(const auto& range:ranges)
      if(range.overlaps(a,b)) return true;
    return false;
    }
  };

// The game owns a placement for as long as its VOB exists. Only the native
// body is resident. Model instances and draw cells have no ownership here.
class TerrainObjects final {
  using Body=CollisionWorld::CollisionBody;
  public:
    // Files and terrain queries use 64 m cells. Placements can change in
    // narrower strips without rebuilding the terrain shape.
    static constexpr int32_t Subdivisions=16;
    static constexpr int32_t CellSize=ChunkId::Size/Subdivisions;
    static int32_t cell(double cm);

    struct CellHash {
      size_t operator()(std::pair<int32_t,int32_t> key) const {
        return uint32_t(key.first)*73856093u ^ uint32_t(key.second)*19349663u;
        }
      };
    template<class T>
    using Cells=std::unordered_map<std::pair<int32_t,int32_t>,std::vector<T*>,CellHash>;

    // Probe the changed strips or visit populated cells for a sparse reset.
    template<class T,class Fn>
    static void visitChanges(const Cells<T>& cells,ChunkId a,ChunkId b,bool skip,ChunkId lo,ChunkId hi,Fn visit) {
      const auto width=int64_t(b.x)-a.x+1, height=int64_t(b.z)-a.z+1;
      const bool overlap=skip && a.x<=hi.x && a.z<=hi.z && b.x>=lo.x && b.z>=lo.z;
      if(width<=0 || height<=0)
        return;
      if(width>int64_t(cells.size()) || height>int64_t(cells.size()) ||
         (!overlap && width>int64_t(cells.size())/height)) {
        for(const auto& [key,entries]:cells) {
          const auto [x,z]=key;
          if(x>=a.x && x<=b.x && z>=a.z && z<=b.z &&
             !(overlap && x>=lo.x && x<=hi.x && z>=lo.z && z<=hi.z))
            visit(x,z,entries);
          }
        return;
        }
      for(int64_t x=a.x;x<=b.x;++x) {
        const bool kept=overlap && x>=lo.x && x<=hi.x;
        for(int64_t z=a.z;z<=b.z;++z) {
          if(kept && z>=lo.z && z<=hi.z) {
            z=hi.z;
            continue;
            }
          auto it=cells.find({int32_t(x),int32_t(z)});
          if(it!=cells.end())
            visit(int32_t(x),int32_t(z),it->second);
          }
        }
      }

    // Scan only changed strips when possible. A wide entry can be reported by
    // several ranges, so callers deduplicate owners before creating bodies.
    template<class T,class Fn>
    static void visitChanges(const Cells<T>& cells,std::span<const TerrainRange> ranges,
                             std::span<const TerrainRange> skip,Fn visit) {
      for(const auto& range:ranges) {
        const TerrainRange* previous=nullptr;
        for(const auto& old:skip)
          if(old.overlaps(range.lo,range.hi)) {
            previous=&old;
            break;
            }
        if(previous && *previous==range) continue;
        visitChanges(cells,range.lo,range.hi,previous!=nullptr,
                     previous ? previous->lo : ChunkId{},previous ? previous->hi : ChunkId{},
                     [&](int32_t x,int32_t z,const auto& row) {
          if(skip.size()<2 || !TerrainRange::overlapsAny(skip,{x,z},{x,z}))
            visit(range,x,z,row);
          });
        }
      }

    explicit TerrainObjects(CollisionWorld& world):world(world) {}
    ~TerrainObjects();
    void setComponentQueue(WorldEntities::ComponentQueue* value) { queue=value; }

    struct Surface {
      std::unique_ptr<Body> body;
      JPH::TransformedShape shape;
      };
    // Startup queries borrow the original shape and an identity for exclusions,
    // without registering the placement in the solver.
    void visitStartup(const JPH::AABox& bounds,const std::function<void(const Surface&)>& visit);

    class Entry final {
      public:
        ~Entry();
        void move(const Tempest::Matrix4x4& transform);
        void setPayload(void* value,int type);
        const Tempest::Matrix4x4& matrix() const { return pose; }

      private:
        friend class TerrainObjects;
        Entry(TerrainObjects& index,std::unique_ptr<Body>& body,JPH::ShapeRefC shape,const PhysicVbo& mesh,
              float friction,bool kinematic,std::string_view label,asset::MaterialGroup material,StaticShape* source);
        void create(std::vector<JPH::BodyID>* batch=nullptr);
        JPH::TransformedShape transformed(const Tempest::Matrix4x4& matrix) const;

        TerrainObjects* index;
        std::unique_ptr<Body>& body;
        const uint64_t id;
        const JPH::ShapeRefC shape;
        const PhysicVbo* mesh;
        StaticShape* source;
        const float friction;
        const bool kinematic;
        const std::string label;
        const asset::MaterialGroup material;
        Tempest::Matrix4x4 pose;
        ChunkId lo{},hi{};
        float minY=0,maxY=0;
        bool indexed=false;
        void* payload=nullptr;
        int payloadType=0;
      };

    std::unique_ptr<Entry> add(std::unique_ptr<Body>& body,JPH::ShapeRefC shape,const PhysicVbo& mesh,
                               const Tempest::Matrix4x4& transform,float friction,bool kinematic,
                               std::string_view label,asset::MaterialGroup material,StaticShape* source=nullptr);
    struct Preparation {
      // The registry outlives the window. Only the owner touches its address.
      StaticShape* target;
      std::string name;
      bool split;
      std::shared_ptr<PhysicMeshShape> ready;
      void build();
      void install();
      };
    std::vector<Preparation> prepare(std::span<const TerrainRange> ranges) const;
    // Gather live poses only at publication. Keep the old set until every
    // entrant and the rest of the terrain transaction have succeeded.
    void publish(std::span<const TerrainRange> ranges,const std::function<void()>& commit);
    void publish(ChunkId lo,ChunkId hi,const std::function<void()>& commit) {
      const TerrainRange range{lo,hi};
      publish({&range,1},commit);
      }
    struct PublishStats {
      size_t entering=0,leaving=0;
      double selectMs=0,createMs=0,addMs=0,removeMs=0,commitMs=0;
      };
    const PublishStats& lastPublish() const { return publishStats; }
    void reset();
    std::set<const Body*> exportShapes(const std::function<void(const JPH::TransformedShape&,uint8_t)>& visit,bool movers) const;

  private:
    struct ById {
      bool operator()(const Entry* a,const Entry* b) const {return a->id<b->id;}
      };
    using Entries=std::set<Entry*,ById>;
    WorldEntities::ComponentQueue* queue=nullptr;
    void publishBatch(std::span<const TerrainRange> ranges,const std::function<void()>& commit);
    void unlink(Entry& entry);
    CollisionWorld& world;
    PublishStats publishStats;
    uint64_t nextId=0;
    Cells<Entry> cells;
    Entries entries;
    std::mutex startupMutex;
    std::unordered_map<Entry*,Surface> startup;
    Surface makeSurface(const Entry& entry) const;
    std::vector<TerrainRange> installed;
  };
