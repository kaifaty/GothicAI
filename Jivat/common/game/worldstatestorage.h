#pragma once

#include <Tempest/ODevice>
#include "worldbase.h"

#include <string>
#include <vector>
#include <cstdint>
#include <memory>

class World;
class GameSession;
class Serialize;

// One snapshot owns all joined regions. The entry path identifies its coordinate
// frame. The story side can change without moving any objects between entries.
struct RegionalSave final {
  const WorldRegions::Region* frame = nullptr;
  WorldRegions::Passages      pair;
  bool                        other = false;
  bool                        visited = false;
  bool                        addon = false;
  bool                        inAddon = false;
  bool                        visitedAddon = false;
    bool                        ocean = false;

  uint8_t             layout() const { return addon ? 6 : pair.mine ? 5 : pair.oreTrail ? 4 : 1; }
  static RegionalSave read(Serialize& fin, const WorldRegions::Region& frame);
  static RegionalSave checkSlot(Serialize& fin);
  static void         checkBlocks(Serialize& fin,bool verify);
  void                save(Serialize& fout) const;
  bool                operator==(const RegionalSave&) const = default;
  };

class WorldStateStorage final {
  public:
    WorldStateStorage()=default;
    WorldStateStorage(World &w);
    WorldStateStorage(const WorldStateStorage&)=delete;
    WorldStateStorage(WorldStateStorage&&)=default;
    WorldStateStorage& operator = (WorldStateStorage&&)=default;

    bool                 isEmpty() const { return storage.empty(); }
    void                 save(Serialize& fout) const;
    void                 load(Serialize& fin);
    void                 restore(World& world) const;
    size_t               storedBytes() const { return storage.size(); }

    bool                 compareName(std::string_view name) const;
    bool                 owns(std::string_view world) const;

    std::string          name;
    RegionalSave         region;

  private:
    std::string entry() const { return "worlds/"+name+".zip"; }
    std::vector<uint8_t> storage; // Single-member archive ready for verbatim copy.
  };
