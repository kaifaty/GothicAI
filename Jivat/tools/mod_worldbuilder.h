#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace modkit {

struct BuiltWaypoint {
  std::string          name;
  std::array<float, 3> pos = {0.f, 0.f, 0.f};
  std::array<float, 3> dir = {0.f, 0.f, 1.f};
  bool                 freePoint = false;
  };

struct BuiltZone {
  std::string          id;
  std::string          shape = "box";
  std::array<float, 3> center = {0.f, 0.f, 0.f};
  std::array<float, 3> halfExtents = {100.f, 100.f, 100.f};
  };

struct BuiltSpawn {
  std::string          name;
  std::string          archetype;
  std::array<float, 3> pos = {0.f, 0.f, 0.f};
  int32_t              count = 1;
  float                radius = 0.f;
  };

struct BuiltMobPlacement {
  std::string          name;
  std::string          mob;
  std::array<float, 3> pos = {0.f, 0.f, 0.f};
  float                yaw = 0.f;
  };

struct BuiltLight {
  std::string          name;
  std::array<float, 3> pos = {0.f, 0.f, 0.f};
  float                range = 500.f;
  };

struct WorldBuildOptions {
  std::filesystem::path glbPath;
  std::filesystem::path outDir;
  std::string           worldName;
  int32_t               chunkSize = 6400;
  bool                  verifyCollision = true;
  bool                  bakeNavmesh = true;
  std::filesystem::path worldsJsonPath;
  std::string           modId;
  std::string           worldId;
  };

struct WorldBuildReport {
  bool                          ok = false;
  std::string                   error;
  std::string                   worldName;
  uint64_t                      triangles = 0;
  uint64_t                      vertices = 0;
  size_t                        chunks = 0;
  size_t                        materials = 0;
  bool                          collisionVerified = false;
  uint64_t                      collisionTriangles = 0;
  bool                          navmeshBaked = false;
  uint64_t                      navmeshTiles = 0;
  uint64_t                      navmeshPolygons = 0;
  uint64_t                      navmeshBytes = 0;
  std::string                   startWaypoint;
  std::array<float, 3>          startPoint = {0.f, 0.f, 0.f};
  std::vector<BuiltWaypoint>    waypoints;
  std::vector<BuiltZone>        zones;
  std::vector<BuiltSpawn>       spawns;
  std::vector<BuiltMobPlacement> mobs;
  std::vector<BuiltLight>       lights;
  };

// Converts a standard glTF 2.0 binary (.glb) scene exported from Blender into
// a standalone GothicAI world package (world.json, chunks/<x>_<z>.glb,
// unreferenced.bin, optional Jolt collision verification + Recast/Detour navmesh.bin,
// and optional data/worlds.json template).
WorldBuildReport buildWorldFromGlb(const WorldBuildOptions& opts);

} // namespace modkit
