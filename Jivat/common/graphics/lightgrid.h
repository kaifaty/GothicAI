#pragma once

#include <Tempest/Vec>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// The lookups of LightGroup over its lights' ids, without a device: CPU only, checked by gothic-render-lookup-contract.

// Which lights may reach a place: cells of 1024 cm over world XZ, each with the ids of the lights over it. The cells
// lie in one hash table, the ids one after another in one array. visit() writes nothing: any number of threads may
// ask at once while nobody changes the grid.
class LightGrid final {
  public:
    static constexpr float  CellCm   = 1024.f;
    static constexpr size_t MaxLoose = 64;

    bool isDirty() const { return dirty; }
    void invalidate()    { dirty = true; }

    // Building: begin(), place() for every light that shines, finish().
    void begin(size_t lights) {
      entries.assign(lights, Entry{});
      loose.clear();
      }

    // padR: how far from `at` the light may reach with its animation, a margin over the range of now
    void place(size_t id, const Tempest::Vec3& at, float padR) {
      entries[id] = Entry{at.x, at.z, padR, false, rectOf(at, padR)};
      }

    void finish() {
      std::fill(slots.begin(), slots.end(), Slot{});
      used = 0;
      size_t total = 0;
      for(const Entry& e : entries)
        eachCell(e.cells, [&](int32_t cx, int32_t cz) {
          ++insert(keyOf(cx, cz)).count;
          ++total;
          });
      ids.resize(total);
      uint32_t end = 0;
      for(Slot& s : slots) {
        end    += s.count;
        s.first = end;
        }
      // from the last light to the first: the ids of a cell ascend
      for(size_t i = entries.size(); i-- > 0;)
        eachCell(entries[i].cells, [&](int32_t cx, int32_t cz) {
          ids[--slots[slotOf(keyOf(cx, cz))].first] = uint32_t(i);
          });
      dirty = false;
      }

    // The light has moved or grown: past its margin it goes to the loose ones, that every question looks through.
    // A grid with too many of them, or one that does not know the light, is to be built again.
    void moved(size_t id, const Tempest::Vec3& at, float range) {
      if(dirty)
        return;
      if(id >= entries.size()) {
        dirty = true;
        return;
        }
      if(range <= 0.f)
        return;
      Entry& e = entries[id];
      if(e.loose)
        return;
      if(std::abs(at.x - e.x) + range <= e.padR && std::abs(at.z - e.z) + range <= e.padR)
        return;
      e.loose = true;
      loose.push_back(uint32_t(id));
      if(loose.size() > MaxLoose)
        dirty = true;
      }

    // f(id) once for every light that may shine within reach of `at`, and for some that do not.
    template<class F>
    void visit(const Tempest::Vec3& at, float reach, F&& f) const {
      if(used == 0 && loose.empty())
        return;
      const Rect q = rectOf(at, reach);
      if(used != 0)
        eachCell(q, [&](int32_t cx, int32_t cz) {
          const Slot& s = slots[slotOf(keyOf(cx, cz))];
          for(uint32_t k = s.first, end = s.first + s.count; k < end; ++k) {
            // a light over several of the cells asked for is told in the first of them
            const Rect& r = entries[ids[k]].cells;
            if(cx == std::max(q.x0, r.x0) && cz == std::max(q.z0, r.z0))
              f(ids[k]);
            }
          });
      for(const uint32_t id : loose) {
        const Rect& r = entries[id].cells;
        if(r.x0 > q.x1 || r.x1 < q.x0 || r.z0 > q.z1 || r.z1 < q.z0)
          f(id);
        }
      }

  private:
    struct Rect final {
      // both ends are in; empty by default, and then no other rect meets it
      int32_t x0 = INT32_MAX, x1 = INT32_MIN, z0 = INT32_MAX, z1 = INT32_MIN;
      };
    struct Entry final {
      float x = 0, z = 0, padR = 0;
      bool  loose = false;
      Rect  cells;
      };
    struct Slot final {
      uint64_t key   = 0;
      uint32_t first = 0;
      uint32_t count = 0; // 0: a free slot
      };

    static int32_t  coord(float cm) { return int32_t(std::floor(cm*(1.f/CellCm))); }
    static uint64_t keyOf(int32_t cx, int32_t cz) { return (uint64_t(uint32_t(cx)) << 32) | uint64_t(uint32_t(cz)); }
    static Rect     rectOf(const Tempest::Vec3& at, float r) {
      return Rect{coord(at.x - r), coord(at.x + r), coord(at.z - r), coord(at.z + r)};
      }
    template<class F>
    static void eachCell(const Rect& r, F&& f) {
      for(int32_t cz = r.z0; cz <= r.z1; ++cz)
        for(int32_t cx = r.x0; cx <= r.x1; ++cx)
          f(cx, cz);
      }

    // the slot of the key, or the free one where it would lie
    size_t slotOf(uint64_t key) const {
      const size_t mask = slots.size() - 1u;
      size_t       i    = size_t((key*0x9E3779B97F4A7C15ull) >> 32) & mask;
      while(slots[i].count != 0 && slots[i].key != key)
        i = (i + 1u) & mask;
      return i;
      }

    Slot& insert(uint64_t key) {
      if((used + 1u)*2u > slots.size()) {
        std::vector<Slot> was(std::max<size_t>(64u, slots.size()*2u));
        was.swap(slots);
        for(const Slot& s : was)
          if(s.count != 0)
            slots[slotOf(s.key)] = s;
        }
      Slot& s = slots[slotOf(key)];
      if(s.count == 0) {
        s.key = key;
        ++used;
        }
      return s;
      }

    std::vector<Entry>    entries;
    std::vector<Slot>     slots;    // a power of two of them, at most half taken
    std::vector<uint32_t> ids;
    std::vector<uint32_t> loose;
    size_t                used  = 0;
    bool                  dirty = true;
  };

// Which lights keep moving: a torch in a walking hand, a flying bolt, a flame that trembles. Such a light is volatile
// and its shadow is not cached; one that stands for a window of ticks is still again. A tick costs the lights that
// moved within the window, not all of them.
class LightMoves final {
  public:
    static constexpr uint8_t WindowTicks = 16u;

    void push() { streak.push_back(0u); movedNow.push_back(0u); }
    void pop()  { reset(streak.size() - 1u); streak.pop_back(); movedNow.pop_back(); }

    // a new light in the place of an old one
    void reset(size_t id) {
      if(!isListed(id))
        return;
      streak  [id] = 0u;
      movedNow[id] = 0u;
      const auto it = std::find(listed.begin(), listed.end(), uint32_t(id));
      *it = listed.back();
      listed.pop_back();
      }

    void moved(size_t id) {
      if(id >= streak.size())
        return;
      if(!isListed(id))
        listed.push_back(uint32_t(id));
      movedNow[id] = 1u;
      }

    bool isVolatile(size_t id) const { return streak[id] > WindowTicks; }

    // Once per tick of the game's time. Returns how many lights turned volatile or still.
    size_t advance() {
      size_t turned = 0, kept = 0;
      for(const uint32_t id : listed) {
        const uint8_t prev = streak[id];
        // the first move starts the window (1..16), a second one within it makes the light volatile (17..32)
        const uint8_t next = movedNow[id] == 0u ? uint8_t(prev - 1u) :
                             prev == 0u         ? WindowTicks        : uint8_t(WindowTicks*2u);
        movedNow[id] = 0u;
        streak  [id] = next;
        turned += size_t((next > WindowTicks) != (prev > WindowTicks));
        if(next != 0u)
          listed[kept++] = id;
        }
      listed.resize(kept);
      return turned;
      }

    size_t listedCount() const { return listed.size(); }

  private:
    // a light is on the list exactly while it has a streak or has moved since the last tick
    bool isListed(size_t id) const { return streak[id] != 0u || movedNow[id] != 0u; }

    std::vector<uint8_t>  streak;
    std::vector<uint8_t>  movedNow;
    std::vector<uint32_t> listed;
  };
