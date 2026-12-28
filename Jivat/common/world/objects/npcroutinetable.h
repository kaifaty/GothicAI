#pragma once

#include "game/gametime.h"
#include "game/scripttypes.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class WayPoint;

namespace NpcRoutineTable {
struct Row final {
  gtime            start;
  gtime            end;
  ScriptFn         callback;
  const WayPoint*  point = nullptr;
  std::string      fallbackName;

  std::string_view wayPointName() const;
  };

struct SharedTable final {
  bool             immutable = true;
  std::vector<Row> rows;
  };

// The NPC resolves the point in its own world before appending the row.
void add(std::vector<Row>& routines, gtime start, gtime end, uint32_t callback,
         const WayPoint* point, std::string_view name);
}

class NpcRoutineTables final {
  public:
    NpcRoutineTables() = default;
    NpcRoutineTables(const NpcRoutineTables&)            = delete;
    NpcRoutineTables& operator=(const NpcRoutineTables&) = delete;
    NpcRoutineTables(NpcRoutineTables&&)                 = delete;
    NpcRoutineTables& operator=(NpcRoutineTables&&)      = delete;

    std::shared_ptr<NpcRoutineTable::SharedTable> intern(const std::vector<NpcRoutineTable::Row>& rows);
    std::shared_ptr<NpcRoutineTable::SharedTable> intern(std::vector<NpcRoutineTable::Row>&& rows);

    void syncRevision(uint32_t rev);
    const std::shared_ptr<NpcRoutineTable::SharedTable>* findRoutine(uint32_t routineId) const noexcept;
    void cacheRoutine(uint32_t routineId, std::shared_ptr<NpcRoutineTable::SharedTable> table);
    const std::shared_ptr<NpcRoutineTable::SharedTable>* findNpcKey(std::string_view key) const noexcept;
    void cacheNpcKey(std::string key, std::shared_ptr<NpcRoutineTable::SharedTable> table);

    size_t tableCount() const noexcept { return index.size(); }

  private:
    struct RowsPtrLess final {
      bool operator()(const std::vector<NpcRoutineTable::Row>* a,
                      const std::vector<NpcRoutineTable::Row>* b) const noexcept;
      };

    struct TransparentStringHash final {
      using is_transparent = void;
      size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
      size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
      };

    std::map<const std::vector<NpcRoutineTable::Row>*, std::shared_ptr<NpcRoutineTable::SharedTable>, RowsPtrLess> index;
    uint32_t cacheRevision = 0;
    std::unordered_map<uint32_t, std::shared_ptr<NpcRoutineTable::SharedTable>> byRoutineId;
    std::unordered_map<std::string, std::shared_ptr<NpcRoutineTable::SharedTable>, TransparentStringHash, std::equal_to<>> byNpcKey;
  };
