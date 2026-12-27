#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <stdexcept>

#include "game/rpgvocabulary.h"
#include "game/scripttypes.h"

// World-owned interned tables for Npc perceptions (33 x ScriptFn = 264 B) and
// talents (2 x 22 x int32_t = 176 B). Most NPCs share a handful of presets, so
// storing two uint32_t handles (8 B) on Npc saves 432 B/Npc (~432 MB at 1M NPCs)
// with zero per-NPC heap allocations and stable const references via std::deque.
// Interning uses a worst-case O(log K) ordered map keyed by stable pointers into
// the deque so save-supplied tables cannot trigger quadratic hash collisions.

class NpcPerceptionTables final {
  public:
    using Table = std::array<ScriptFn, PERC_Count>;

    NpcPerceptionTables() {
      tables.emplace_back(); // ID 0: all perceptions disabled (ScriptFn{})
      index.emplace(&tables.back(), uint32_t(0));
      }

    NpcPerceptionTables(const NpcPerceptionTables&)            = delete;
    NpcPerceptionTables& operator=(const NpcPerceptionTables&) = delete;
    NpcPerceptionTables(NpcPerceptionTables&&)                 = delete;
    NpcPerceptionTables& operator=(NpcPerceptionTables&&)      = delete;

    const Table& get(uint32_t id) const noexcept {
      return id < tables.size() ? tables[id] : tables[0];
      }

    ScriptFn at(uint32_t id, PercType t) const noexcept {
      if(size_t(t) >= PERC_Count)
        return ScriptFn();
      return get(id)[size_t(t)];
      }

    uint32_t set(uint32_t id, size_t slot, ScriptFn fn) {
      if(slot >= PERC_Count)
        return id;
      const auto& cur = get(id);
      if(cur[slot] == fn)
        return id;
      Table next = cur;
      next[slot] = fn;
      return intern(next);
      }

    uint32_t intern(const Table& table) {
      if(auto it = index.find(&table); it != index.end())
        return it->second;
      if(tables.size() >= std::numeric_limits<uint32_t>::max())
        throw std::length_error("NpcPerceptionTables: table limit exceeded");
      const uint32_t newId = uint32_t(tables.size());
      tables.push_back(table);
      try {
        index.emplace(&tables.back(), newId);
        }
      catch(...) {
        tables.pop_back();
        throw;
        }
      return newId;
      }

    size_t tableCount() const noexcept { return tables.size(); }

  private:
    struct TablePtrLess final {
      bool operator()(const Table* a, const Table* b) const noexcept {
        for(size_t i = 0; i < PERC_Count; ++i) {
          if((*a)[i].ptr != (*b)[i].ptr)
            return (*a)[i].ptr < (*b)[i].ptr;
          }
        return false;
        }
      };

    std::deque<Table>                             tables;
    std::map<const Table*, uint32_t, TablePtrLess> index;
  };

class NpcTalentTables final {
  public:
    struct Table final {
      int32_t sk[TALENT_MAX_G2] = {};
      int32_t vl[TALENT_MAX_G2] = {};
      };

    NpcTalentTables() {
      tables.emplace_back(); // ID 0: all-zero talents
      index.emplace(&tables.back(), uint32_t(0));
      }

    NpcTalentTables(const NpcTalentTables&)            = delete;
    NpcTalentTables& operator=(const NpcTalentTables&) = delete;
    NpcTalentTables(NpcTalentTables&&)                 = delete;
    NpcTalentTables& operator=(NpcTalentTables&&)      = delete;

    const Table& get(uint32_t id) const noexcept {
      return id < tables.size() ? tables[id] : tables[0];
      }

    int32_t skill(uint32_t id, size_t slot) const noexcept {
      return slot < TALENT_MAX_G2 ? get(id).sk[slot] : 0;
      }

    int32_t value(uint32_t id, size_t slot) const noexcept {
      return slot < TALENT_MAX_G2 ? get(id).vl[slot] : 0;
      }

    uint32_t setSkill(uint32_t id, size_t slot, int32_t lvl) {
      if(slot >= TALENT_MAX_G2)
        return id;
      const auto& cur = get(id);
      if(cur.sk[slot] == lvl)
        return id;
      Table next = cur;
      next.sk[slot] = lvl;
      return intern(next);
      }

    uint32_t setValue(uint32_t id, size_t slot, int32_t lvl) {
      if(slot >= TALENT_MAX_G2)
        return id;
      const auto& cur = get(id);
      if(cur.vl[slot] == lvl)
        return id;
      Table next = cur;
      next.vl[slot] = lvl;
      return intern(next);
      }

    uint32_t intern(const Table& table) {
      if(auto it = index.find(&table); it != index.end())
        return it->second;
      if(tables.size() >= std::numeric_limits<uint32_t>::max())
        throw std::length_error("NpcTalentTables: table limit exceeded");
      const uint32_t newId = uint32_t(tables.size());
      tables.push_back(table);
      try {
        index.emplace(&tables.back(), newId);
        }
      catch(...) {
        tables.pop_back();
        throw;
        }
      return newId;
      }

    size_t tableCount() const noexcept { return tables.size(); }

  private:
    struct TablePtrLess final {
      bool operator()(const Table* a, const Table* b) const noexcept {
        for(size_t i = 0; i < TALENT_MAX_G2; ++i) {
          if(a->sk[i] != b->sk[i])
            return a->sk[i] < b->sk[i];
          }
        for(size_t i = 0; i < TALENT_MAX_G2; ++i) {
          if(a->vl[i] != b->vl[i])
            return a->vl[i] < b->vl[i];
          }
        return false;
        }
      };

    std::deque<Table>                             tables;
    std::map<const Table*, uint32_t, TablePtrLess> index;
  };

class NpcProtectionTables final {
  public:
    static constexpr uint32_t InvalidId = uint32_t(-1);
    using Table = std::array<int32_t, PROT_MAX>;

    NpcProtectionTables() {
      tables.emplace_back(); // ID 0: all-zero protections
      index.emplace(&tables.back(), uint32_t(0));
      }

    NpcProtectionTables(const NpcProtectionTables&)            = delete;
    NpcProtectionTables& operator=(const NpcProtectionTables&) = delete;
    NpcProtectionTables(NpcProtectionTables&&)                 = delete;
    NpcProtectionTables& operator=(NpcProtectionTables&&)      = delete;

    const Table& table(uint32_t id) const noexcept {
      return id < tables.size() ? tables[id] : tables[0];
      }

    uint32_t intern(const Table& tbl) {
      if(auto it = index.find(&tbl); it != index.end())
        return it->second;
      if(tables.size() >= std::numeric_limits<uint32_t>::max() - 1u)
        throw std::length_error("NpcProtectionTables: table limit exceeded");
      const uint32_t newId = uint32_t(tables.size());
      tables.push_back(tbl);
      try {
        index.emplace(&tables.back(), newId);
        }
      catch(...) {
        tables.pop_back();
        throw;
        }
      return newId;
      }

    size_t tableCount() const noexcept { return tables.size(); }

  private:
    struct TablePtrLess final {
      bool operator()(const Table* a, const Table* b) const noexcept {
        for(size_t i = 0; i < PROT_MAX; ++i) {
          if((*a)[i] != (*b)[i])
            return (*a)[i] < (*b)[i];
          }
        return false;
        }
      };

    std::deque<Table>                             tables;
    std::map<const Table*, uint32_t, TablePtrLess> index;
  };
