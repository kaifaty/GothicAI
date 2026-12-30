#pragma once

#include "watercascade.h"
#include "waterfalls.h"

#include <Tempest/Matrix4x4>
#include <Tempest/VertexBuffer>
#include <Tempest/IndexBuffer>
#include <filesystem>
#include <future>
#include <utility>

class DynamicWorld;

// One packet follows one section of the baked flow until it hits a body.
// A diverted packet leaves its original path permanently, including its impact.
class WaterfallStream final {
  public:
    using Vec = Tempest::Vec3;
    struct Stats {
      uint32_t diverted = 0, landed = 0, rockHits = 0, onActors = 0, settled = 0;
      double divertedFlux = 0, landedFlux = 0, settledFlux = 0, flyingFlux = 0;
      float firstFlight = 0;
      Vec firstContact, firstImpact;
      };
    const Stats& stats() const { return counts; }
    // The solver's water on its way down, by pool. What was taken is split between the packets released next, each
    // brings its part to where it lands: taken = landed + lost + waiting + in flight.
    struct Balance { double taken = 0, landed = 0, lost = 0, waiting = 0, flying = 0; }; // m3
    void load(const std::filesystem::path& dir);
    std::vector<WaterCascade::Fall> edges() const;
    void take(const WaterCascade::Volumes& volume);
    // The world has no water above this fall's edge. The level of its pool already holds what falls, so the packets
    // bring no water, only their blow.
    void setUnfed(size_t pool) { pools[pool].unfed=true; }
    std::vector<WaterCascade::Arrival> takeArrivals() { return std::exchange(arrivals,{}); }
    Balance balance(size_t pool) const;
    bool empty() const { return lanes.empty(); }
    void beginContacts();
    void obstacle(uint64_t id, Vec center, Vec halfSize, Vec velocity, bool actor);
    void advance(const DynamicWorld* physics, uint64_t tick);
    void prepare(Vec camera, uint8_t frame, bool compute, const Tempest::Matrix4x4& viewProject);

    // One record per source. The compute pass expands at most four lobes
    // per source and builds three draw commands without a CPU readback.
    struct VisualFrame {
      struct Push {
        float eye[3], fraction;
        uint32_t parcels, impacts, sprays, patches;
        uint32_t sprayOffset, ranges, count, groups;
        float phase;
        } push = {};
      Tempest::StorageBuffer input, scratch, scan, commands;
      };
    const VisualFrame& visual() const { return visualGpu[slot]; }
    const Tempest::StorageBuffer& profiles() const { return atlas; }
    bool indirect() const { return visual().push.count!=0; }
    bool nearPool(Vec pos) const;
    const Tempest::StorageBuffer* poolFoam() const { return pools.empty() ? nullptr : &foamGpu[slot]; }
    Tempest::Vec4 screenBounds(const Tempest::Matrix4x4& viewProject) const;
    // On-disk layout, also read as three packed words by waterfall_surface.vert.
    struct SurfaceVertex {
      int16_t x,y,z;
      int8_t nx,ny,nz;
      uint8_t lane,centiseconds,air;
      };
    struct Geometry {
      Tempest::VertexBuffer<SurfaceVertex> vertices;
      Tempest::IndexBuffer<uint16_t> indices;
      size_t index = size_t(-1), count = 0;
      unsigned users = 0;
      Vec lo,hi;
      Tempest::Vec4 screenBounds(const Tempest::Matrix4x4& viewProject) const;
      };
    struct Skin {
      struct Frame {
        const Geometry* geometry = nullptr;
        float weight = 0;
        } frames[4];
      Tempest::StorageBuffer lanes;
      size_t cleanSite = size_t(-1);
      };
    const auto& skins() const { return skinGpu[slot]; }
    uint32_t detailCount() const { return fineCount; }
    uint32_t diffuseCount() const { return softCount; }
    uint32_t count() const { return uint32_t(draw.size()); }
    const Tempest::StorageBuffer& buffer() const { return gpu[slot]; }

  private:
    struct Section { float t; Vec p; float speed, radius; };
    struct Lane { std::vector<Section> path; size_t source, pool, offset; };
    struct Profile { float dx, dz, radius, air; };
    // Version 2 samples are indexed by release frame across the whole flight.
    struct Branch {
      float dx, dz, major, air, minor, angle, vx, vy, vz, flux;
      };
    struct SurfaceFrame {
      std::vector<SurfaceVertex> vertices;
      std::vector<uint16_t> indices;
      Vec lo,hi;
      };
    struct SurfaceRecord {
      size_t offset, vertices, indices;
      size_t bytes() const { return vertices*sizeof(SurfaceVertex)+indices*sizeof(uint16_t); }
      };
    struct Pool {
      static constexpr int N=65;
      Vec center;
      float cell=0, fps=0;
      size_t frames=0;
      std::vector<Profile> profiles;
      std::vector<Branch> branches;
      size_t firstLane=0, laneCount=0;
      Vec spillTime = {};
      std::filesystem::path surfacePath;
      std::vector<SurfaceRecord> mesh;
      struct Page {
        size_t first = size_t(-1);
        std::vector<SurfaceFrame> frames;
        uint64_t readNs=0, checkNs=0;
        };
      Page ready;
      std::future<Page> pending;
      size_t branchOffset=0, sprayOffset=0;
      size_t previewStride=1, foamIndex=size_t(-1);
      uint32_t seedBase=0;
      bool nearDetail=false;
      Balance water;
      bool unfed=false;
      bool foamVisible=false;
      float detail=0.f;
      double lastTime=-1;
      std::vector<Geometry> resident;
      void request(size_t start,size_t count,bool immediate);
      void upload(size_t index,const SurfaceFrame& frame,bool deviceLocal);
      bool active=true;
      float reach=0;
      bool diverted=false;
      bool near(Vec p,float margin) const;
      struct Spray { float x,y,z,life,vx,vy,vz,kind; };
      std::vector<Spray> spray;
      std::array<float,N*N> mask={};
      float wet(Vec p) const;
      };
    struct Site;
    void loadSite(const Site& site);
    struct Body { Vec p, size, v; uint64_t id; bool actor; Vec travel = {}; };
    struct Packet {
      size_t lane;
      float age, seed;
      Vec p, v;
      float radius, strength;
      bool free = false, deferred = false;
      uint64_t lastBody = 0;
      float contactAge = 0;
      Vec contact = {};
      float air = 0;
      size_t section = 1;
      Vec radial = {};
      Vec arrival = {};
      float major = 0, minor = 0, angle = 0;
      size_t release = 0;
      float phase = 0;
      float volume = 0; // m3 of the solver's water
      uint64_t order = 0;
      int64_t born = 0;
      };
    // Above the plunge zone the height of a branched release is independent
    // of its lateral motion. One small clock table serves all releases.
    struct Flight {
      struct Sample { float age, y; size_t section; };
      size_t table=0;
      std::vector<Sample> clock;
      std::vector<Packet> ring;
      Vec lo={}, hi={};
      float radius=0, motion=0;
      bool continuous=true;
      size_t first=0, count=0;
      void clear() { first=count=0; }
      };
    void buildFlight(size_t lane);
    void enqueue(Packet p,int64_t born,int64_t now);
    void activate();
    struct RockRay {
      Vec from, to, v={}, n={};
      bool hasCol=false;
      };
    void advanceImpacts(const DynamicWorld* physics,float seconds);
    void drift(size_t begin,size_t end,const DynamicWorld* physics,float seconds);
    void locate(Packet& p,const Flight& path,int64_t now) const;
    void collectVisible(Vec camera,const Tempest::Matrix4x4* view=nullptr);
    void uploadProfiles();
    bool prepareVisual(Vec camera,const Tempest::Matrix4x4& view);
    Tempest::StorageBuffer atlas;
    std::vector<Tempest::Vec4> sources;
    std::array<VisualFrame,WaterfallSystem::MaxFrames> visualGpu;
    struct Impact {
      Vec p, v;
      float age, seed, strength;
      bool diverted, foam = false, plume = false;
      size_t site = 0;
      bool transported = false;
      };
    void follow(Packet& p) const;
    Packet emitPacket(size_t lane) const;
    void arrive(Packet& p,Vec old,float seconds);
    void addFoam(size_t first);
    void replayFlat(int64_t first,int64_t last,size_t site=size_t(-1));
    void step(const DynamicWorld* physics, float seconds);
    void wake(size_t site);
    void updateActivity();
    Vec eye = {};
    bool haveEye = false;
    void render(Vec camera, float fraction);
    void prepareSkin(Vec camera);
    size_t residentBytes=0;
    bool streamOnly=false, retainSurfaces=false;
    void updateSurfaces(Vec camera,double seconds);
    std::vector<float> coverage;
    std::array<std::vector<Skin>,WaterfallSystem::MaxFrames> skinGpu;

    Stats counts;
    float fraction = 0, duration = 0;
    std::vector<Pool> pools;
    std::vector<float> foamData;
    void prepareFoam(Vec camera,const Tempest::Matrix4x4& viewProject);
    std::array<Tempest::StorageBuffer,WaterfallSystem::MaxFrames> foamGpu;
    int64_t stepId = -1;
    std::vector<Lane> lanes;
    std::vector<std::vector<Vec>> hits;
    uint64_t nextOrder=0;
    std::vector<Flight> flights;
    std::vector<Packet> packets;
    std::vector<RockRay> rockRays;
    std::vector<const Packet*> visible;
    std::vector<const Packet*> byRelease;
    std::vector<Impact> impacts;
    std::vector<WaterCascade::Arrival> arrivals;
    std::vector<Packet> released;
    std::vector<Body> bodies, previous;
    std::vector<Waterfalls::Particle> draw;
    uint32_t softCount = 0, fineCount = 0;
    std::array<Tempest::StorageBuffer,WaterfallSystem::MaxFrames> gpu;
    size_t slot = 0;
  };
