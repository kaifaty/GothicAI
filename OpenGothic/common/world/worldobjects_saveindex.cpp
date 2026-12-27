#include "worldobjects.h"

#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>

static uint64_t hashMobsiPtr(const void* ptr) noexcept {
  uint64_t x = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ptr));
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
  }

static size_t nextSaveMobsiIndexCap(size_t n) noexcept {
  const size_t minCap = std::max<size_t>(16, (n * 3 + 1) / 2);
  return size_t(1) << static_cast<unsigned>(std::bit_width(minCap - 1));
  }

static size_t nextSaveItemRecordIndexCap(size_t n) noexcept {
  const size_t maxEntries = std::max<size_t>(1, n) * 2;
  const size_t minCap     = std::max<size_t>(16, (maxEntries * 3 + 1) / 2);
  return size_t(1) << static_cast<unsigned>(std::bit_width(minCap - 1));
  }

void WorldObjects::SaveMobsiIndex::invalidate() noexcept {
#if INTPTR_MAX == INT64_MAX
  static_assert(sizeof(Entry) == 16);
#if !defined(_MSC_VER) || !defined(_DEBUG)
  static_assert(sizeof(SaveMobsiIndex) <= 48);
#endif
#endif
  built     = false;
  entries.clear();
  mask      = 0;
  builtSize = 0;
  }

void WorldObjects::SaveMobsiIndex::build(const WorldObjects& wo) {
  const bool probed = (wo.mobsiIdProbe != nullptr);
  const auto t0     = probed ? std::chrono::steady_clock::now()
                             : std::chrono::steady_clock::time_point{};

  const size_t n = wo.interactiveObj.size();
  assert(n < size_t(std::numeric_limits<uint32_t>::max()));

  const size_t cap = nextSaveMobsiIndexCap(n);
  mask = cap - 1;
  entries.assign(cap, Entry{});

  Interactive* const* arr = wo.interactiveObj.data();
  for(size_t i = 0; i < n; ++i) {
    const void* p = arr[i];
    if(p == nullptr)
      continue;
    size_t pos = static_cast<size_t>(hashMobsiPtr(p)) & mask;
    bool duplicate = false;
    while(entries[pos].ptr != nullptr) {
      if(entries[pos].ptr == p) {
        duplicate = true;
        break;
        }
      pos = (pos + 1) & mask;
      }
    if(!duplicate)
      entries[pos] = Entry{p, static_cast<uint32_t>(i)};
    }
  builtSize = n;
  built     = true;

  if(probed) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - t0).count();
    ++wo.mobsiIdProbe->indexBuilds;
    if(ns > 0)
      wo.mobsiIdProbe->indexBuildNs += static_cast<uint64_t>(ns);
    wo.mobsiIdProbe->indexBytes = std::max(
        wo.mobsiIdProbe->indexBytes,
        static_cast<uint64_t>(entries.capacity() * sizeof(Entry)));
    wo.mobsiIdProbe->indexCapacity = std::max(
        wo.mobsiIdProbe->indexCapacity,
        static_cast<uint64_t>(entries.size()));
    }
  }

uint32_t WorldObjects::SaveMobsiIndex::lookup(const WorldObjects& wo, const void* ptr) {
  const size_t n          = wo.interactiveObj.size();
  Interactive* const* arr = wo.interactiveObj.data();
  if(n <= SmallSaveThreshold) {
    for(size_t i = 0; i < n; ++i)
      if(arr[i] == ptr)
        return static_cast<uint32_t>(i);
    return uint32_t(-1);
    }
  if(!built || builtSize != n)
    build(wo);
  size_t pos = static_cast<size_t>(hashMobsiPtr(ptr)) & mask;
  for(;;) {
    const Entry& e = entries[pos];
    if(e.ptr == nullptr)
      return uint32_t(-1);
    if(e.ptr == ptr)
      return e.slot;
    pos = (pos + 1) & mask;
    }
  }

uint32_t WorldObjects::SaveMobsiIndex::lookupProbed(const WorldObjects& wo, const void* ptr, uint64_t& visited) {
  const size_t n          = wo.interactiveObj.size();
  Interactive* const* arr = wo.interactiveObj.data();
  if(n <= SmallSaveThreshold) {
    for(size_t i = 0; i < n; ++i) {
      ++visited;
      if(arr[i] == ptr)
        return static_cast<uint32_t>(i);
      }
    return uint32_t(-1);
    }
  if(!built || builtSize != n)
    build(wo);
  size_t pos = static_cast<size_t>(hashMobsiPtr(ptr)) & mask;
  for(;;) {
    ++visited;
    const Entry& e = entries[pos];
    if(e.ptr == nullptr)
      return uint32_t(-1);
    if(e.ptr == ptr)
      return e.slot;
    pos = (pos + 1) & mask;
    }
  }

WorldObjects::SaveMobsiIndexScope::SaveMobsiIndexScope(const WorldObjects& wo) noexcept
  : owner(wo) {
  if(owner.activeSaveMobsiIndex == nullptr && !owner.saveMobsiIndexBypass) {
    owner.activeSaveMobsiIndex = &storage;
    owns = true;
    }
  }

WorldObjects::SaveMobsiIndexScope::~SaveMobsiIndexScope() noexcept {
  if(owns && owner.activeSaveMobsiIndex == &storage)
    owner.activeSaveMobsiIndex = nullptr;
  }

void WorldObjects::SaveItemRecordIndex::invalidate() noexcept {
#if INTPTR_MAX == INT64_MAX
  static_assert(sizeof(Entry) == 16);
#if !defined(_MSC_VER) || !defined(_DEBUG)
  static_assert(sizeof(SaveItemRecordIndex) <= 48);
#endif
#endif
  built     = false;
  entries.clear();
  mask      = 0;
  builtSize = 0;
  }

void WorldObjects::SaveItemRecordIndex::build(const WorldObjects& wo) {
  const bool probed = (wo.itmIdProbe != nullptr);
  const auto t0     = probed ? std::chrono::steady_clock::now()
                             : std::chrono::steady_clock::time_point{};

  const size_t n = wo.itemArr.size();
  assert(n < size_t(std::numeric_limits<uint32_t>::max()));

  const size_t cap = nextSaveItemRecordIndexCap(n);
  mask = cap - 1;
  entries.assign(cap, Entry{});

  auto insertPtr = [&](const void* p, uint32_t slot) {
    if(p == nullptr)
      return;
    size_t pos = static_cast<size_t>(hashMobsiPtr(p)) & mask;
    while(entries[pos].ptr != nullptr) {
      if(entries[pos].ptr == p)
        return;
      pos = (pos + 1) & mask;
      }
    entries[pos] = Entry{p, slot};
    };

  const auto* arr = wo.itemArr.data();
  for(size_t i = 0; i < n; ++i) {
    if(arr[i] == nullptr)
      continue;
    const uint32_t slot = static_cast<uint32_t>(i);
    insertPtr(arr[i].get(), slot);
    insertPtr(&arr[i]->handle(), slot);
    }
  builtSize = n;
  built     = true;

  if(probed) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - t0).count();
    ++wo.itmIdProbe->indexBuilds;
    if(ns > 0)
      wo.itmIdProbe->indexBuildNs += static_cast<uint64_t>(ns);
    wo.itmIdProbe->indexBytes = std::max(
        wo.itmIdProbe->indexBytes,
        static_cast<uint64_t>(entries.capacity() * sizeof(Entry)));
    wo.itmIdProbe->indexCapacity = std::max(
        wo.itmIdProbe->indexCapacity,
        static_cast<uint64_t>(entries.size()));
    }
  }

uint32_t WorldObjects::SaveItemRecordIndex::lookup(const WorldObjects& wo, const void* ptr) {
  const size_t n  = wo.itemArr.size();
  const auto* arr = wo.itemArr.data();
  if(n <= SmallSaveThreshold) {
    for(size_t i = 0; i < n; ++i)
      if(arr[i].get() == ptr || &arr[i]->handle() == ptr)
        return static_cast<uint32_t>(i);
    return uint32_t(-1);
    }
  if(!built || builtSize != n)
    build(wo);
  size_t pos = static_cast<size_t>(hashMobsiPtr(ptr)) & mask;
  for(;;) {
    const Entry& e = entries[pos];
    if(e.ptr == nullptr)
      return uint32_t(-1);
    if(e.ptr == ptr)
      return e.slot;
    pos = (pos + 1) & mask;
    }
  }

uint32_t WorldObjects::SaveItemRecordIndex::lookupProbed(const WorldObjects& wo, const void* ptr, uint64_t& visited) {
  const size_t n  = wo.itemArr.size();
  const auto* arr = wo.itemArr.data();
  if(n <= SmallSaveThreshold) {
    for(size_t i = 0; i < n; ++i) {
      ++visited;
      if(arr[i].get() == ptr || &arr[i]->handle() == ptr)
        return static_cast<uint32_t>(i);
      }
    return uint32_t(-1);
    }
  if(!built || builtSize != n)
    build(wo);
  size_t pos = static_cast<size_t>(hashMobsiPtr(ptr)) & mask;
  for(;;) {
    ++visited;
    const Entry& e = entries[pos];
    if(e.ptr == nullptr)
      return uint32_t(-1);
    if(e.ptr == ptr)
      return e.slot;
    pos = (pos + 1) & mask;
    }
  }

void WorldObjects::invalidateSaveItemRecordIndex() const noexcept {
  if(activeSaveItemRecordIndex != nullptr)
    activeSaveItemRecordIndex->invalidate();
  }

WorldObjects::SaveItemRecordIndexScope::SaveItemRecordIndexScope(const WorldObjects& wo) noexcept
  : owner(wo) {
  if(owner.activeSaveItemRecordIndex == nullptr && !owner.saveItemRecordIndexBypass) {
    owner.activeSaveItemRecordIndex = &storage;
    owns = true;
    }
  }

WorldObjects::SaveItemRecordIndexScope::~SaveItemRecordIndexScope() noexcept {
  if(owns && owner.activeSaveItemRecordIndex == &storage)
    owner.activeSaveItemRecordIndex = nullptr;
  }

uint32_t WorldObjects::itmId(const Item* ptr) const {
  if(itmIdProbe == nullptr) [[likely]] {
    if(ptr == nullptr)
      return uint32_t(-1);
    const uint32_t idx = ptr->itemArrIdx;
    if(idx != uint32_t(-1) && size_t(idx) < itemArr.size() && itemArr[idx].get() == ptr)
      return idx;
    return uint32_t(-1);
    }

  const auto t0 = std::chrono::steady_clock::now();
  ++itmIdProbe->calls;
  uint32_t ret = uint32_t(-1);
  if(ptr != nullptr) {
    ++itmIdProbe->visited;
    const uint32_t idx = ptr->itemArrIdx;
    if(idx != uint32_t(-1) && size_t(idx) < itemArr.size() && itemArr[idx].get() == ptr)
      ret = idx;
    }
  if(itmIdProbe->recordedIds != nullptr)
    itmIdProbe->recordedIds->push_back(ret);
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - t0).count();
  if(ns > 0)
    itmIdProbe->elapsedNs += static_cast<uint64_t>(ns);
  return ret;
  }

uint32_t WorldObjects::itmId(std::nullptr_t) const {
  return itmId(static_cast<const void*>(nullptr));
  }

uint32_t WorldObjects::itmId(const void* ptr) const {
  if(itmIdProbe == nullptr) {
    if(ptr == nullptr && !saveItemRecordIndexBypass) [[likely]]
      return uint32_t(-1);
    if(activeSaveItemRecordIndex != nullptr && !saveItemRecordIndexBypass)
      return activeSaveItemRecordIndex->lookup(*this, ptr);
    const size_t n = itemArr.size();
    for(size_t i = 0; i < n; ++i)
      if(itemArr[i].get() == ptr || &itemArr[i]->handle() == ptr)
        return static_cast<uint32_t>(i);
    return uint32_t(-1);
    }

  const auto t0 = std::chrono::steady_clock::now();
  ++itmIdProbe->calls;
  uint32_t ret = uint32_t(-1);
  if(ptr == nullptr) {
    const bool bypassNull = saveItemRecordIndexBypass || itmIdProbe->bypassNullFastPath;
    if(bypassNull) {
      const size_t n   = itemArr.size();
      uint64_t visited = 0;
      for(size_t i = 0; i < n; ++i) {
        ++visited;
        if(itemArr[i].get() == ptr || &itemArr[i]->handle() == ptr) {
          ret = static_cast<uint32_t>(i);
          break;
          }
        }
      itmIdProbe->visited += visited;
      }
    } else {
    uint64_t visited = 0;
    if(activeSaveItemRecordIndex != nullptr && !saveItemRecordIndexBypass) {
      ret = activeSaveItemRecordIndex->lookupProbed(*this, ptr, visited);
      } else {
      const size_t n = itemArr.size();
      for(size_t i = 0; i < n; ++i) {
        ++visited;
        if(itemArr[i].get() == ptr || &itemArr[i]->handle() == ptr) {
          ret = static_cast<uint32_t>(i);
          break;
          }
        }
      }
    itmIdProbe->visited += visited;
    }
  if(itmIdProbe->recordedIds != nullptr)
    itmIdProbe->recordedIds->push_back(ret);
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - t0).count();
  if(ns > 0)
    itmIdProbe->elapsedNs += static_cast<uint64_t>(ns);
  return ret;
  }

uint32_t WorldObjects::mobsiId(const void* ptr) const {
  if(mobsiIdProbe == nullptr) {
    if(ptr == nullptr && !saveMobsiIndexBypass) [[likely]]
      return uint32_t(-1);
    if(activeSaveMobsiIndex != nullptr && !saveMobsiIndexBypass)
      return activeSaveMobsiIndex->lookup(*this, ptr);
    Interactive* const* arr = interactiveObj.data();
    const size_t n          = interactiveObj.size();
    for(size_t i = 0; i < n; ++i)
      if(arr[i] == ptr)
        return static_cast<uint32_t>(i);
    return uint32_t(-1);
    }

  const auto t0 = std::chrono::steady_clock::now();
  ++mobsiIdProbe->calls;
  uint32_t ret = uint32_t(-1);
  if(ptr == nullptr) {
    const bool bypassNull = saveMobsiIndexBypass || mobsiIdProbe->bypassNullFastPath;
    if(bypassNull) {
      Interactive* const* arr = interactiveObj.data();
      const size_t n          = interactiveObj.size();
      uint64_t visited        = 0;
      for(size_t i = 0; i < n; ++i) {
        ++visited;
        if(arr[i] == ptr) {
          ret = static_cast<uint32_t>(i);
          break;
          }
        }
      mobsiIdProbe->visited += visited;
      }
    } else {
    uint64_t visited = 0;
    if(activeSaveMobsiIndex != nullptr && !saveMobsiIndexBypass) {
      ret = activeSaveMobsiIndex->lookupProbed(*this, ptr, visited);
      } else {
      Interactive* const* arr = interactiveObj.data();
      const size_t n          = interactiveObj.size();
      for(size_t i = 0; i < n; ++i) {
        ++visited;
        if(arr[i] == ptr) {
          ret = static_cast<uint32_t>(i);
          break;
          }
        }
      }
    mobsiIdProbe->visited += visited;
    }
  if(mobsiIdProbe->recordedIds != nullptr)
    mobsiIdProbe->recordedIds->push_back(ret);
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - t0).count();
  if(ns > 0)
    mobsiIdProbe->elapsedNs += static_cast<uint64_t>(ns);
  return ret;
  }

void WorldObjects::rebuildNpcPtrIndex() const {
  const bool probed = (npcIdProbe != nullptr);
  const auto t0     = probed ? std::chrono::steady_clock::now()
                             : std::chrono::steady_clock::time_point{};
  npcValidSet.rebuild(npcArr.size(), [this](size_t i) { return npcArr[i].get(); });
  if(probed && !npcValidSet.slots.empty()) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - t0).count();
    ++npcIdProbe->indexBuilds;
    if(ns > 0)
      npcIdProbe->indexBuildNs += static_cast<uint64_t>(ns);
    npcIdProbe->indexBytes = std::max(
        npcIdProbe->indexBytes,
        static_cast<uint64_t>(npcValidSet.slots.capacity() * sizeof(NpcPtrIndex::Entry)));
    npcIdProbe->indexCapacity = std::max(
        npcIdProbe->indexCapacity,
        static_cast<uint64_t>(npcValidSet.slots.size()));
    }
  }

uint32_t WorldObjects::npcId(const Npc* ptr) const {
  if(npcIdProbe == nullptr) {
    if(ptr == nullptr)
      return uint32_t(-1);
    if(npcIdIndexBypass || npcArr.size() <= NpcPtrIndex::SmallThreshold ||
       (inAnimPass && npcValidSet.dirty)) {
      if(!npcIdIndexBypass && !inAnimPass && npcArr.size() <= NpcPtrIndex::SmallThreshold) {
        if(!npcValidSet.slots.empty()) {
          npcValidSet.slots.clear();
          npcValidSet.count = 0;
          }
        npcValidSet.dirty = false;
        }
      for(size_t i = 0; i < npcArr.size(); ++i)
        if(npcArr[i].get() == ptr)
          return static_cast<uint32_t>(i);
      return uint32_t(-1);
      }
    if(npcValidSet.dirty)
      rebuildNpcPtrIndex();
    return npcValidSet.find(ptr);
    }

  const auto t0 = std::chrono::steady_clock::now();
  ++npcIdProbe->calls;
  uint32_t ret = uint32_t(-1);
  if(ptr != nullptr) {
    uint64_t visited = 0;
    if(npcIdIndexBypass || npcArr.size() <= NpcPtrIndex::SmallThreshold ||
       (inAnimPass && npcValidSet.dirty)) {
      if(!npcIdIndexBypass && !inAnimPass && npcArr.size() <= NpcPtrIndex::SmallThreshold) {
        if(!npcValidSet.slots.empty()) {
          npcValidSet.slots.clear();
          npcValidSet.count = 0;
          }
        npcValidSet.dirty = false;
        }
      for(size_t i = 0; i < npcArr.size(); ++i) {
        ++visited;
        if(npcArr[i].get() == ptr) {
          ret = static_cast<uint32_t>(i);
          break;
          }
        }
      } else {
      if(npcValidSet.dirty)
        rebuildNpcPtrIndex();
      ret = npcValidSet.findProbed(ptr, visited);
      }
    npcIdProbe->visited += visited;
    }
  if(npcIdProbe->recordedIds != nullptr)
    npcIdProbe->recordedIds->push_back(ret);
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - t0).count();
  if(ns > 0)
    npcIdProbe->elapsedNs += static_cast<uint64_t>(ns);
  return ret;
  }
