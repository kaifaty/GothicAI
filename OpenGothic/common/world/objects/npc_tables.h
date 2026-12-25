#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <unordered_map>

#include "game/rpgvocabulary.h"
#include "game/scripttypes.h"

// World-owned interned tables for Npc perceptions (33 x ScriptFn = 264 B) and
// talents (2 x 22 x int32_t = 176 B). Most NPCs share a handful of presets, so
// storing two uint32_t handles (8 B) on Npc saves 432 B/Npc (~432 MB at 1M NPCs)
// with zero per-NPC heap allocations and stable const references via std::deque.

class NpcPerceptionTables final {
  public:
    using Table = std::array<ScriptFn, PERC_Count>;

    NpcPerceptionTables() {
      tables.emplace_back(); // ID 0: all perceptions disabled (ScriptFn{})
      index.emplace(tables.back(), uint32_t(0));
      }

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
      if(auto it = index.find(table); it != index.end())
        return it->second;
      const uint32_t newId = uint32_t(tables.size());
      tables.push_back(table);
      index.emplace(tables.back(), newId);
      return newId;
      }

    size_t tableCount() const noexcept { return tables.size(); }

  private:
    struct TableHash final {
      size_t operator()(const Table& t) const noexcept {
        uint64_t h = 0xcbf29ce484222325ull;
        for(const auto& fn : t) {
          h ^= uint64_t(fn.ptr);
          h *= 0x100000001b3ull;
          }
        return size_t(h ^ (h >> 33));
        }
      };

    std::deque<Table>                          tables;
    std::unordered_map<Table, uint32_t, TableHash> index;
  };

class NpcTalentTables final {
  public:
    struct Table final {
      int32_t sk[TALENT_MAX_G2] = {};
      int32_t vl[TALENT_MAX_G2] = {};

      bool operator==(const Table& other) const noexcept {
        return std::memcmp(sk, other.sk, sizeof(sk)) == 0 &&
               std::memcmp(vl, other.vl, sizeof(vl)) == 0;
        }
      };

    NpcTalentTables() {
      tables.emplace_back(); // ID 0: all-zero talents
      index.emplace(tables.back(), uint32_t(0));
      }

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
      if(auto it = index.find(table); it != index.end())
        return it->second;
      const uint32_t newId = uint32_t(tables.size());
      tables.push_back(table);
      index.emplace(tables.back(), newId);
      return newId;
      }

    size_t tableCount() const noexcept { return tables.size(); }

  private:
    struct TableHash final {
      size_t operator()(const Table& t) const noexcept {
        uint64_t h = 0xcbf29ce484222325ull;
        for(size_t i = 0; i < TALENT_MAX_G2; ++i) {
          const uint64_t pair = (uint64_t(uint32_t(t.sk[i])) << 32) | uint64_t(uint32_t(t.vl[i]));
          h ^= pair;
          h *= 0x100000001b3ull;
          }
        return size_t(h ^ (h >> 33));
        }
      };

    std::deque<Table>                              tables;
    std::unordered_map<Table, uint32_t, TableHash> index;
  };
