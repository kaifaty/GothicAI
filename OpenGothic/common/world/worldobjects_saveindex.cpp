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

uint32_t WorldObjects::itmId(const void* ptr) const {
  if(ptr == nullptr)
    return uint32_t(-1);
  for(size_t i = 0; i < itemArr.size(); ++i)
    if(&itemArr[i]->handle() == ptr)
      return static_cast<uint32_t>(i);
  return uint32_t(-1);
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

static uint64_t hashNpcPtr(const Npc* ptr) noexcept {
  uint64_t x = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ptr));
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
  }

static size_t nextSaveNpcIndexCap(size_t n) noexcept {
  const size_t minCap = std::max<size_t>(16, (n * 3 + 1) / 2);
  return size_t(1) << std::bit_width(minCap - 1);
  }

void WorldObjects::SaveNpcIndex::invalidate() noexcept {
  built = false;
  entries.clear();
  mask = 0;
  }

void WorldObjects::SaveNpcIndex::build(const WorldObjects& wo) {
  const bool probed = (wo.npcIdProbe!=nullptr);
  const auto t0 = probed ? std::chrono::steady_clock::now()
                         : std::chrono::steady_clock::time_point{};

  const size_t n   = wo.npcArr.size();
  const size_t cap = nextSaveNpcIndexCap(n);
  mask = cap - 1;
  entries.assign(cap, Entry{});

  for(size_t i=0; i<n; ++i) {
    const Npc* p = wo.npcArr[i].get();
    if(p==nullptr)
      continue;
    size_t pos = static_cast<size_t>(hashNpcPtr(p)) & mask;
    while(entries[pos].ptr!=nullptr)
      pos = (pos + 1) & mask;
    entries[pos] = Entry{p, static_cast<uint32_t>(i)};
    }
  built = true;

  if(probed) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - t0).count();
    ++wo.npcIdProbe->indexBuilds;
    if(ns>0)
      wo.npcIdProbe->indexBuildNs += static_cast<uint64_t>(ns);
    wo.npcIdProbe->indexBytes = std::max(
        wo.npcIdProbe->indexBytes,
        static_cast<uint64_t>(entries.capacity() * sizeof(Entry)));
    wo.npcIdProbe->indexCapacity = std::max(
        wo.npcIdProbe->indexCapacity,
        static_cast<uint64_t>(entries.size()));
    }
  }

uint32_t WorldObjects::SaveNpcIndex::lookup(const WorldObjects& wo, const Npc* ptr) {
  if(wo.npcArr.size()<=SmallSaveThreshold) {
    for(size_t i=0; i<wo.npcArr.size(); ++i)
      if(wo.npcArr[i].get()==ptr)
        return static_cast<uint32_t>(i);
    return uint32_t(-1);
    }
  if(!built)
    build(wo);
  size_t pos = static_cast<size_t>(hashNpcPtr(ptr)) & mask;
  for(;;) {
    const Entry& e = entries[pos];
    if(e.ptr==ptr)
      return e.slot;
    if(e.ptr==nullptr)
      return uint32_t(-1);
    pos = (pos + 1) & mask;
    }
  }

uint32_t WorldObjects::SaveNpcIndex::lookupProbed(const WorldObjects& wo, const Npc* ptr, uint64_t& visited) {
  if(wo.npcArr.size()<=SmallSaveThreshold) {
    for(size_t i=0; i<wo.npcArr.size(); ++i) {
      ++visited;
      if(wo.npcArr[i].get()==ptr)
        return static_cast<uint32_t>(i);
      }
    return uint32_t(-1);
    }
  if(!built)
    build(wo);
  size_t pos = static_cast<size_t>(hashNpcPtr(ptr)) & mask;
  for(;;) {
    ++visited;
    const Entry& e = entries[pos];
    if(e.ptr==ptr)
      return e.slot;
    if(e.ptr==nullptr)
      return uint32_t(-1);
    pos = (pos + 1) & mask;
    }
  }

WorldObjects::SaveNpcIndexScope::SaveNpcIndexScope(const WorldObjects& wo) noexcept
  : owner(wo) {
  if(owner.activeSaveNpcIndex==nullptr && !owner.saveNpcIndexBypass) {
    owner.activeSaveNpcIndex = &storage;
    owns = true;
    }
  }

WorldObjects::SaveNpcIndexScope::~SaveNpcIndexScope() noexcept {
  if(owns && owner.activeSaveNpcIndex==&storage)
    owner.activeSaveNpcIndex = nullptr;
  }

uint32_t WorldObjects::npcId(const Npc *ptr) const {
  if(npcIdProbe==nullptr) {
    if(ptr==nullptr)
      return uint32_t(-1);
    if(activeSaveNpcIndex!=nullptr)
      return activeSaveNpcIndex->lookup(*this,ptr);
    for(size_t i=0;i<npcArr.size();++i)
      if(npcArr[i].get()==ptr)
        return static_cast<uint32_t>(i);
    return uint32_t(-1);
    }

  const auto t0 = std::chrono::steady_clock::now();
  ++npcIdProbe->calls;
  uint32_t ret = uint32_t(-1);
  if(ptr!=nullptr) {
    uint64_t visited = 0;
    if(activeSaveNpcIndex!=nullptr) {
      ret = activeSaveNpcIndex->lookupProbed(*this,ptr,visited);
      } else {
      for(size_t i=0;i<npcArr.size();++i) {
        ++visited;
        if(npcArr[i].get()==ptr) {
          ret = static_cast<uint32_t>(i);
          break;
          }
        }
      }
    npcIdProbe->visited += visited;
    }
  if(npcIdProbe->recordedIds!=nullptr)
    npcIdProbe->recordedIds->push_back(ret);
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - t0).count();
  if(ns>0)
    npcIdProbe->elapsedNs += static_cast<uint64_t>(ns);
  return ret;
  }
