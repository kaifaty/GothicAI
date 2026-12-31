#pragma once

#include <array>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "graphics/rangeallocator.h"

namespace Tempest { class Texture2d; }

// What the bindless texture arrays of DrawBuckets hold, slot by slot. A bucket's own maps sit at its index; runs of
// further maps (animation frames, fringes, the layers of the ground) fill the arrays from the end, so that new buckets
// do not move them. Equal runs share their slots. CPU state only: `changed` lists what the descriptors have to follow.
class BucketTextures final {
  public:
    using Texture = Tempest::Texture2d;
    using Maps    = std::array<const Texture*,3>;  // albedo, normal and ORM at one index of the three arrays
    using Slot    = std::pair<uint8_t,uint32_t>;   // array, index
    enum : uint8_t { Albedo, Normal, Orm, WaterVat, Count };

    struct Run final {
      uint32_t first = 0; // from the end of the arrays
      uint32_t users = 0;
      };
    using RunRef = const std::pair<const std::vector<Maps>,Run>*;

    // Empties the arrays; they grow when the buckets and the runs met so far do not fit, and never shrink:
    // a new size recreates the descriptor arrays and every cached descriptor set with them.
    void     reset(size_t buckets, bool materialMaps);
    bool     fits(size_t buckets) const { return buckets+runSlots.end()<=capacity; }

    void     setBucket(uint32_t id, const std::array<const Texture*,Count>& maps);
    // Past the capacity a run only counts its slots: the caller resets the arrays and places everything again.
    RunRef   acquire(std::vector<Maps> maps);
    void     release(RunRef run);
    uint32_t firstSlot(RunRef run) const { return uint32_t(capacity-run->second.first-run->first.size()); }

    const std::vector<const Texture*>& operator[](size_t array) const { return slots[array]; }
    const std::vector<Slot>&           users(const Texture* texture) const;

    // Slots written since the caller last cleared the list, repeats included. A slot is listed even if it gets the
    // same address again: the texture behind it may be another one.
    std::vector<Slot> changed;

  private:
    struct MapsHash {
      size_t operator()(const std::vector<Maps>& maps) const noexcept;
      };

    void     set(uint8_t array, uint32_t index, const Texture* texture);
    void     write(RunRef run, bool present);

    size_t                                                capacity = 0;
    std::array<std::vector<const Texture*>,Count>         slots;
    std::array<std::vector<uint32_t>,Count>               place; // of a slot in the list of its texture's users
    std::unordered_map<const Texture*,std::vector<Slot>>  textureUsers;
    std::unordered_map<std::vector<Maps>,Run,MapsHash>    runs;
    RangeAllocator                                        runSlots;
  };
