#pragma once

#include "worldchunks.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "asset/worldtypes.h"
#include "asset/flame.h"
#include "worldentities.h"
#include "sceneinstance.h"

// Non-mesh .ZEN data, shared by the converter and the engine base loader.
// Independent placement keys and component blocks live in worldentities.h.
// Coordinates are Gothic centimetres. See docs/asset-migration.md.
namespace WorldData {

struct Triangle { std::array<asset::Vec3,3> point; };
struct Room {
  asset::Vec3 min, max;
  std::vector<Triangle> triangles;
  };

// One volume per BSP sector, including empty rooms, in source order.
bool isIndoor(asset::BspTreeType mode, const std::vector<Room>& rooms, const asset::Vec3& point);

// Indexed room-volume accelerator shared by PortalRooms::Volumes and WorldData::compare().
// Drops empty rooms, builds flat room/triangle AABB BVHs, precomputes primary-ray Möller–Trumbore
// terms, uses 2-of-3 majority early exit, and performs zero heap allocations on steady queries.
class RoomVolumes final {
  public:
    RoomVolumes() = default;
    RoomVolumes(asset::BspTreeType mode, const std::vector<Room>& volumes);

    void reset(asset::BspTreeType mode, const std::vector<Room>& volumes);
    bool isIndoor(const asset::Vec3& point) const;

    size_t roomCount() const noexcept { return rooms.size() + unboundedRooms.size(); }
    size_t triangleCount() const noexcept { return triGeom.size(); }
    size_t memoryBytes() const noexcept;

  private:
    struct BvhNode {
      double minX = 0., minY = 0., minZ = 0.;
      double maxX = 0., maxY = 0., maxZ = 0.;
      uint32_t first = 0; // child0 index if count == 0 (child1 == first + 1), else first primitive index
      uint32_t count = 0;
      };
    struct IndexedRoom {
      asset::Vec3 min {};
      asset::Vec3 max {};
      uint32_t triBegin = 0;
      uint32_t triCount = 0;
      uint32_t bvhRoot = UINT32_MAX;
      };
    struct TriGeom {
      asset::Vec3 a {};
      asset::Vec3 b {};
      asset::Vec3 c {};
      };
    struct TriRay {
      double px = 0., py = 0., pz = 0.;
      double determinant = 0.; // 0. marks |det| < 1e-9 (skipped at query time)
      };

    bool indoorWorld = false;
    bool hasRooms = false;
    asset::Vec3 worldMin {};
    asset::Vec3 worldMax {};
    std::vector<IndexedRoom> rooms;
    std::vector<IndexedRoom> unboundedRooms;
    std::vector<BvhNode> roomBvh;
    std::vector<TriGeom> triGeom;
    std::array<std::vector<TriRay>, 2> triRay;
    std::vector<BvhNode> triBvh;

    bool testRoom(const IndexedRoom& room, const asset::Vec3& point) const;
  };

struct Data {
  WorldChunkSource source;
  bool physicsStreaming=false;
  std::string name;
  asset::Aabb bbox = asset::Aabb::zero();
  std::vector<std::shared_ptr<WorldEntities::SceneEntry>> scene;
  // Standalone world.json supplies points and lights without source objects.
  std::vector<WorldEntities::Placement> authored;
  std::shared_ptr<asset::WayNet> waynet;
  // Raw mesh polygon references are omitted, as specified for bsp.bin.
  asset::BspTree bsp {};
  std::vector<Room> rooms;
  };

void write(const Data& data, const std::filesystem::path& dir);
Data read(const std::filesystem::path& dir, const std::filesystem::path& overrideDir = {});
// Complete own object records, references and ordered waypoint/edge comparison.
// Individual retained BSP fields and room floats.
// Also samples isIndoor on a grid of at most 400 cm spacing at three heights.
// Empty on equality, otherwise includes the first differing field and values.
std::string compare(const Data& expected, const Data& actual);

// Dialog tracks share keys by local index, including across presets.
struct DialogCamera {
  std::string name;
  asset::Vec3 position;
  asset::Mat3 rotation;
  asset::CameraSettings settings {};
  std::vector<uint32_t> positions, targets;
  };

// Parent-first order. Positions in a stock group share the archive frame.
// Layer roots are authored in socket space and can add a world-up offset.
struct Attachment {
  std::string key;
  uint32_t parent = UINT32_MAX;
  WorldEntities::Pose pose {};
  std::string mesh, particle;
  bool collision = false;
  std::optional<asset::VisualDecal> sprite;
  asset::SpriteAlignment facing = asset::SpriteAlignment::NONE;
  int32_t bias = 0;
  std::optional<asset::LightPreset> light;
  std::optional<WorldEntities::Sound> sound;
  // Content layer overrides, never part of a stock file.
  float up = 0;
  WorldEntities::LampExtra lamp;
  };

struct AttachmentGroup {
  std::vector<Attachment> nodes;
  bool slotLocal = false;
  };

struct ZenFile {
  WorldChunkSource source;
  std::string kind;
  AttachmentGroup group;
  std::vector<DialogCamera> cameras;
  std::vector<asset::CameraKey> cameraKeys;
  std::vector<asset::LightPreset> light_presets;
  // Only for kind "cutscene_library" (OU.BIN/OU.DAT): the library's roots in archive order, before
  // CutsceneLibrary::load sorts them. Other kinds never write or read this member.
  std::vector<std::shared_ptr<asset::CutsceneBlock>> blocks;
  };

void writeZen(const ZenFile& data, const std::filesystem::path& file);
ZenFile readZen(const std::filesystem::path& file);
// readZen from bytes the caller already holds; `what` names them in errors.
ZenFile parseZen(const std::vector<uint8_t>& bytes, const std::string& what);
std::string compareZen(const ZenFile& expected, const ZenFile& actual);


}
