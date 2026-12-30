#pragma once

#include <Tempest/Vec>
#include "ocean.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <future>
#include <memory>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "asset/worldmesh.h"
#include "worlddata.h"
#include "world/mechanism.h"
#include "worldchunkmanifest.h"

struct ChunkTable;
struct PreparedWorld;

std::future<std::shared_ptr<PreparedWorld>> prepareWorld(std::string_view name,bool paired);

// The shared Gothic II frame is in centimetres. Files, save positions and
// simulation stay in their regional frames. Directions need no translation.
class WorldRegions final {
  public:
    struct Region {
      std::string_view world;
      Tempest::Vec3 origin;

      Tempest::Vec3 toGlobal(const Tempest::Vec3& point) const { return point+origin; }
      Tempest::Vec3 toLocal(const Tempest::Vec3& point) const { return point-origin; }
      };

    struct Source {
      const Region* region;
      ChunkId       local;
      size_t        index; // slot in this region's own manifest and ChunkTable
      };

    struct NpcIdentity {
      std::vector<std::string> variants;
      bool requestedRoutine = false;
      bool addon = false;
      };
    struct Portal {
      std::string from,to,entry;
      };
    const Portal* portal(std::string_view from,std::string_view to) const;
    struct Route {
      std::string start,end,prefix,northEntry,southEntry,northTrigger,southTrigger;
      float centerX = 0, halfWidth = 0, halfDepth = 0;
      bool requiresMine = false;
      std::vector<Tempest::Vec3> points;
      };
    WorldRegions(std::string_view defaults,std::string_view connections,bool legacyAddon=false);
    const Region& addonFrame() const { return island; }
    bool hasOcean() const { return !ocean.empty(); }
    bool overOcean(const Tempest::Vec3& global) const;
    std::vector<OceanPatch> oceanIn(const Region& frame) const;
    std::span<const NpcIdentity> npcIdentities() const { return identities; }
    static std::span<const Region> all();
    static const Region* find(std::string_view world);
    static const Region& neighbour(const Region& active);
    // The portal destination does not participate in the pair's roads or boundary.
    static const Region& addon();
    static bool isAddon(std::string_view world);
    bool addonFits() const { return addonDisjoint; }
    static constexpr uint32_t AddonId = 0x20000000u;
    static constexpr uint32_t NeighbourId = 0x40000000u;
    struct Passages {
      bool oreTrail = false;
      bool mine = false;
      // Canonical pair order, regardless of which map owns the session.
      std::array<std::array<uint8_t,32>,2> indexes = {};
      bool operator==(const Passages&) const = default;
      };
    static Passages installedPassages();
    std::string_view storyAt(Tempest::Vec3 global,std::string_view current) const;
    std::string_view entryAt(Tempest::Vec3 global,std::string_view next,bool mine) const;
    bool replacesPortal(std::string_view destination,std::string_view trigger,std::string_view entrance,bool mine) const;
    // Extend the local waynet before WayMatrix takes its snapshot.
    std::vector<std::shared_ptr<WorldEntities::SceneEntry>> neighbourObjects(
        const Region& active,WorldData::Data& local,Passages passages,
        const WorldEntities::Catalogue& catalogue,WorldEntities::Mechanisms& mechanisms,
        WorldData::Data* rooms=nullptr,PreparedWorld* prepared=nullptr) const;
    std::vector<std::shared_ptr<WorldEntities::SceneEntry>> addonObjects(
        const Region& active,WorldData::Data& local,
        const WorldEntities::Catalogue& catalogue,WorldEntities::Mechanisms& mechanisms,
        WorldData::Data* rooms=nullptr) const;
    static Passages passages(const ChunkTable& active,const ChunkTable& neighbour);
    // All source grid tiles overlapping the shared half-open 64 m cell.
    // These are ownership addresses, not bounds on individual triangles.
    std::span<const Source> sources(ChunkId global) const;
    const Source* sourceAt(const Region& region, const Tempest::Vec3& global) const;
    asset::WorldMesh openNeighbour(const Region& active,ChunkTable& table,Tempest::Vec3& shift,
                                   PreparedWorld* prepared=nullptr) const;
    asset::WorldMesh openAddon(const Region& active,ChunkTable& table,Tempest::Vec3& shift) const;

  private:
    asset::WorldMesh openRegion(const Region& active,const Region& other,ChunkTable& table,
                                Tempest::Vec3& shift,PreparedWorld* prepared) const;
    std::vector<std::shared_ptr<WorldEntities::SceneEntry>> regionObjects(
        const Region& active,const Region& other,WorldData::Data& local,Passages passages,
        const WorldEntities::Catalogue& catalogue,WorldEntities::Mechanisms& mechanisms,
        WorldData::Data* rooms,PreparedWorld* prepared) const;
    Region island=addon();
    std::vector<OceanPatch> ocean;
    bool addonDisjoint = false;
    const Region* south = nullptr;
    float boundaryZ = 0, margin = 0;
    std::vector<Portal> portals;
    std::vector<Route> routes;
    std::vector<NpcIdentity> identities;
    std::map<std::pair<int32_t,int32_t>,std::vector<Source>> grid;
  };

struct WorldBaseResult {
  bool        replaced = false;
  size_t      triangles = 0;
  size_t      chunks = 0;
  double      readMs = 0;
  std::string error;
  };

void loadWorld(WorldData::Data& world, asset::WorldMesh& worldMesh, std::string_view name,
               ChunkTable* chunks = nullptr, bool paired = false, PreparedWorld* prepared = nullptr);
std::shared_ptr<const WorldData::AttachmentGroup> loadAttachments(std::string_view name);

// Select a complete world against the selected base identity, without opening its ZEN.
// Failure leaves outputs untouched. With chunks and catalogue the world may take the catalogue
// start (worldchunkcatalogue.h): the landscape then holds only its materials. loadWorld asks for
// it whenever chunks are requested (including -benchmark and JIVAT_STREAMING=0).
WorldBaseResult tryWorldData(WorldData::Data& world, asset::WorldMesh& worldMesh,
                            std::string_view name, const std::filesystem::path& dir,
                            const std::filesystem::path& overrideDir,
                            const std::vector<std::pair<std::string,uintmax_t>>& baseArchives,
                            const std::map<std::string,std::filesystem::path>* ownMeshes = nullptr,
                            ChunkTable* chunks = nullptr, bool catalogue = false, bool paired = false, PreparedWorld* prepared = nullptr);
