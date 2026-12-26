#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <Tempest/Vec>

// Dense Structure-of-Arrays mirror of WorldObjects::npcArr, indexed by
// Npc::societyDispatchIndex (rebuilt inside WorldObjects::refreshSocietyDispatch).
// Keeps spatial proximity and instance-symbol lookups inside L1/L2 cache instead
// of chasing 4.7 KiB Npc objects across heap pages.
struct NpcSpatialTable final {
  struct PosEntry {
    float    x = 0.f;
    float    y = 0.f;
    float    z = 0.f;
    uint32_t walkInterval = 0;
    };
  static_assert(sizeof(PosEntry) == 16);

  std::vector<PosEntry> pos;
  std::vector<uint32_t> instanceSymbol;

  size_t size() const { return pos.size(); }

  void clear() {
    pos.clear();
    instanceSymbol.clear();
    }

  void resize(size_t n) {
    pos.resize(n);
    instanceSymbol.resize(n, uint32_t(-1));
    }

  void set(size_t idx, const Tempest::Vec3& p, uint32_t symbol, bool walking) {
    pos[idx] = {p.x, p.y, p.z, uint32_t(walking)};
    instanceSymbol[idx] = symbol;
    }

  void push_back(const Tempest::Vec3& p, uint32_t symbol, bool walking) {
    pos.push_back({p.x, p.y, p.z, uint32_t(walking)});
    instanceSymbol.push_back(symbol);
    }

  void pop_back() {
    pos.pop_back();
    instanceSymbol.pop_back();
    }

  void updatePosition(size_t idx, const Tempest::Vec3& p, bool walking) {
    pos[idx] = {p.x, p.y, p.z, uint32_t(walking)};
    }

  void updateInstance(size_t idx, uint32_t symbol) {
    instanceSymbol[idx] = symbol;
    }

  size_t findByInstance(uint32_t symbol, size_t nth) const {
    const uint32_t* syms = instanceSymbol.data();
    const size_t n = instanceSymbol.size();
    for(size_t i = 0; i < n; ++i) {
      if(syms[i] == symbol) {
        if(nth == 0)
          return i;
        --nth;
        }
      }
    return size_t(-1);
    }
  };
