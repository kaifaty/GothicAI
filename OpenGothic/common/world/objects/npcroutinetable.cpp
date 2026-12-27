#include "npcroutinetable.h"
#include "world/waypoint.h"

#include <algorithm>
#include <functional>

std::string_view NpcRoutineTable::Row::wayPointName() const {
  return point!=nullptr ? point->name : fallbackName;
  }

void NpcRoutineTable::add(std::vector<Row>& routines, gtime start, gtime end, uint32_t callback,
                          const WayPoint* point, std::string_view name) {
  Row row;
  row.start=start;
  row.end=end;
  row.callback=callback;
  row.point=point;
  if(point==nullptr)
    row.fallbackName=name;
  routines.push_back(std::move(row));
  std::stable_sort(routines.begin(),routines.end(),[](const Row& left,const Row& right) {
    return left.start<right.start;
    });
  }

bool NpcRoutineTables::RowsPtrLess::operator()(const std::vector<NpcRoutineTable::Row>* a,
                                               const std::vector<NpcRoutineTable::Row>* b) const noexcept {
  if(a->size() != b->size())
    return a->size() < b->size();
  for(size_t i = 0; i < a->size(); ++i) {
    const auto& ra = (*a)[i];
    const auto& rb = (*b)[i];
    if(ra.start != rb.start)
      return ra.start < rb.start;
    if(ra.end != rb.end)
      return ra.end < rb.end;
    if(ra.callback.ptr != rb.callback.ptr)
      return ra.callback.ptr < rb.callback.ptr;
    if(ra.point != rb.point)
      return std::less<const WayPoint*>{}(ra.point, rb.point);
    if(ra.fallbackName != rb.fallbackName)
      return ra.fallbackName < rb.fallbackName;
    }
  return false;
  }

std::shared_ptr<NpcRoutineTable::SharedTable> NpcRoutineTables::intern(const std::vector<NpcRoutineTable::Row>& rows) {
  if(rows.empty())
    return nullptr;
  if(auto it = index.find(&rows); it != index.end())
    return it->second;
  auto table = std::make_shared<NpcRoutineTable::SharedTable>();
  table->immutable = true;
  table->rows = rows;
  index.emplace(&table->rows, table);
  return table;
  }

std::shared_ptr<NpcRoutineTable::SharedTable> NpcRoutineTables::intern(std::vector<NpcRoutineTable::Row>&& rows) {
  if(rows.empty())
    return nullptr;
  if(auto it = index.find(&rows); it != index.end())
    return it->second;
  auto table = std::make_shared<NpcRoutineTable::SharedTable>();
  table->immutable = true;
  table->rows = std::move(rows);
  index.emplace(&table->rows, table);
  return table;
  }

void NpcRoutineTables::syncRevision(uint32_t rev) {
  if(cacheRevision != rev) {
    byRoutineId.clear();
    byNpcKey.clear();
    cacheRevision = rev;
    }
  }

const std::shared_ptr<NpcRoutineTable::SharedTable>* NpcRoutineTables::findRoutine(uint32_t routineId) const noexcept {
  const auto it = byRoutineId.find(routineId);
  return it != byRoutineId.end() ? &it->second : nullptr;
  }

void NpcRoutineTables::cacheRoutine(uint32_t routineId, std::shared_ptr<NpcRoutineTable::SharedTable> table) {
  byRoutineId.insert_or_assign(routineId, std::move(table));
  }

const std::shared_ptr<NpcRoutineTable::SharedTable>* NpcRoutineTables::findNpcKey(std::string_view key) const noexcept {
  const auto it = byNpcKey.find(key);
  return it != byNpcKey.end() ? &it->second : nullptr;
  }

void NpcRoutineTables::cacheNpcKey(std::string key, std::shared_ptr<NpcRoutineTable::SharedTable> table) {
  byNpcKey.insert_or_assign(std::move(key), std::move(table));
  }
