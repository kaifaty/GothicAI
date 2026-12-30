#include "buckettextures.h"

#include <algorithm>
#include <bit>
#include <cassert>

void BucketTextures::reset(size_t buckets, bool materialMaps) {
  constexpr size_t MinCapacity = 1024;
  if(!fits(buckets))
    capacity = std::bit_ceil(std::max(MinCapacity, buckets+runSlots.end()));
  for(size_t i=0; i<Count; ++i) {
    const size_t size = (i==Albedo || materialMaps) ? capacity : 0;
    slots[i].assign(size, nullptr);
    place[i].assign(size, 0);
    }
  textureUsers.clear();
  runs.clear();
  runSlots = RangeAllocator();
  changed.clear();
  }

void BucketTextures::setBucket(uint32_t id, const std::array<const Texture*,Count>& maps) {
  for(uint8_t i=0; i<Count; ++i)
    set(i, id, maps[i]);
  }

BucketTextures::RunRef BucketTextures::acquire(std::vector<Maps> maps) {
  const auto [it, added] = runs.try_emplace(std::move(maps));
  it->second.users++;
  if(added) {
    it->second.first = runSlots.alloc(uint32_t(it->first.size()));
    write(&*it, true);
    }
  return &*it;
  }

void BucketTextures::release(RunRef run) {
  const auto it = runs.find(run->first);
  assert(it!=runs.end() && &*it==run);
  if(--it->second.users>0)
    return;
  write(run, false);
  runSlots.free(it->second.first, uint32_t(it->first.size()));
  runs.erase(it);
  }

const std::vector<BucketTextures::Slot>& BucketTextures::users(const Texture* texture) const {
  static const std::vector<Slot> none;
  const auto it = textureUsers.find(texture);
  return it==textureUsers.end() ? none : it->second;
  }

void BucketTextures::write(RunRef run, bool present) {
  const auto& maps = run->first;
  if(run->second.first+maps.size()>capacity)
    return;
  const uint32_t first = firstSlot(run);
  for(uint32_t i=0; i<maps.size(); ++i)
    for(uint8_t array=0; array<maps[i].size(); ++array)
      set(array, first+i, present ? maps[i][array] : nullptr);
  }

void BucketTextures::set(uint8_t array, uint32_t index, const Texture* texture) {
  if(index>=slots[array].size())
    return;
  auto& dst = slots[array][index];
  changed.emplace_back(array, index);
  if(dst==texture)
    return;
  if(dst!=nullptr) {
    const auto it    = textureUsers.find(dst);
    auto&      users = it->second;
    const auto at    = place[array][index];
    users[at] = users.back();
    place[users[at].first][users[at].second] = at;
    users.pop_back();
    if(users.empty())
      textureUsers.erase(it);
    }
  dst = texture;
  if(texture!=nullptr) {
    auto& users = textureUsers[texture];
    place[array][index] = uint32_t(users.size());
    users.emplace_back(array, index);
    }
  }

size_t BucketTextures::MapsHash::operator()(const std::vector<Maps>& maps) const noexcept {
  uint64_t h = maps.size();
  for(const auto& set : maps)
    for(const auto* texture : set)
      h ^= uint64_t(uintptr_t(texture)) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
  return size_t(h);
  }
