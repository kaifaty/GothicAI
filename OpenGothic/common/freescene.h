#pragma once

#include "camera.h"
#include "resourcetypes.h"
#include "world/chunkresidency.h"

#include <filesystem>
#include <memory>
#include <string_view>

namespace asset { struct WorldMesh; }
class WorldView;

// The table belongs to the caller and must outlive the landscape.
class SceneLandscape final {
  public:
    SceneLandscape(const ChunkTable& table, asset::WorldMesh mesh, std::string_view sky);
    ~SceneLandscape();

    WorldView* view() const { return wview.get(); }
    ChunkResidency& residency() { return *chunks; }
    const ChunkResidency& residency() const { return *chunks; }
    void update(const Camera& camera, const Tempest::Vec3& focus);

  private:
    std::unique_ptr<ChunkResidency> chunks;
    std::unique_ptr<WorldView>      wview;
    ResourceTypes::TextureStartup       startup;
    bool                            loadingPending = true;
  };

// One prepared world. The application supplies platform services, owns the
// scene lifetime and persists the snapshot alongside its own package state.
class FreeScene final {
  public:
    struct State {
      uint64_t          ticks;
      uint64_t          timeMs;
      Camera::SaveState camera;
      };

    FreeScene(const std::filesystem::path& directory, std::string_view sky, const Tempest::Vec3& eye);
    FreeScene(const FreeScene&) = delete;
    FreeScene& operator=(const FreeScene&) = delete;

    Camera& camera() { return cam; }
    WorldView* view() const { return landscape.view(); }
    const ChunkResidency& residency() const { return landscape.residency(); }
    uint64_t tickCount() const { return ticks; }
    uint64_t time() const { return timeMs; }
    void setTime(uint64_t ms) { timeMs = ms; }
    void tick(uint64_t dt);
    void updateLandscape();
    State save() const;
    void restore(const State& state);

  private:
    ChunkTable     table;
    Camera         cam;
    uint64_t       ticks = 0;
    uint64_t       timeMs = 0;
    SceneLandscape landscape;
  };
