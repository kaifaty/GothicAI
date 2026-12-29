#pragma once

#include "graphics/clothgpu.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ClothGpuCfg {

// A new cape has to start behind the back. A body that is still level (it comes out of the water, gets up from the
// ground) waits for one, a leaning one gets it along its spine: hanging straight down from the neck it would start in
// front of the hips and the body would rise through it.
inline bool capeCanHang(const Tempest::Vec3& neck, const Tempest::Vec3& pelvis) {
  const auto spine = neck-pelvis;
  return spine.y>=0.8f*spine.length(); // about 37 degrees from upright
  }

// Up and back of a new cape, from the horizontal back of the shoulders.
inline void capeAlongSpine(const Tempest::Vec3& neck, const Tempest::Vec3& pelvis, Tempest::Vec3& up, Tempest::Vec3& back) {
  const auto spine = neck-pelvis;
  if(spine.length()<1.f)
    return;
  up   = Tempest::Vec3::normalize(spine);
  back = Tempest::Vec3::normalize(back-up*Tempest::Vec3::dotProduct(back,up));
  }

// Who wears a simulated cape. Every tick all the wearers ask anew. When there are more of them than places, the hero
// comes first, then the nearest. The places of those who no longer ask are free before anybody new gets one.
template<class Owner, class Item>
class CapeOwners final {
  public:
    // A cape changes hands only for somebody this much nearer: two at one distance do not take it from each other.
    static constexpr float Nearer = 0.9f;

    struct Wish {
      Owner*           owner = nullptr;
      size_t           armor = 0;
      const ClothDesc* desc  = nullptr; // lives until settle
      float            order = 0;       // distance squared, below zero: the hero
      };

    explicit CapeOwners(size_t limit) : limit(limit) {}

    void begin() { wishes.clear(); }
    void ask(Owner& owner, size_t armor, const ClothDesc& desc, float dist2, bool hero) {
      wishes.push_back({&owner,armor,&desc,hero ? -1.f : std::max(dist2,0.f)});
      }

    // add(desc) gives an Item, an empty one when it has no room; update(owner,item,desc) moves it along
    template<class Add, class Update>
    void settle(Add&& add, Update&& update) {
      asked = wishes.size();
      if(wishes.size()>limit) {
        for(auto& w:wishes)
          if(w.order>0 && entries.contains(w.owner))
            w.order *= Nearer*Nearer;
        std::ranges::stable_sort(wishes,{},&Wish::order);
        wishes.resize(limit);
        }
      ++stamp;
      for(auto& w:wishes)
        if(auto it=entries.find(w.owner); it!=entries.end() && it->second.armor==w.armor && !it->second.item.isEmpty())
          it->second.stamp = stamp;
      std::erase_if(entries,[&](const auto& e) { return e.second.stamp!=stamp; });
      for(auto& w:wishes) {
        auto it = entries.find(w.owner);
        if(it==entries.end()) {
          Item item = add(*w.desc);
          if(item.isEmpty())
            continue;
          it = entries.emplace(w.owner,Entry{w.armor,stamp,std::move(item)}).first;
          ++made;
          }
        update(*w.owner,it->second.item,*w.desc);
        }
      }

    void   clear()                         { entries.clear(); asked = 0; }
    size_t size() const                    { return entries.size(); }
    size_t wearers() const                 { return asked; } // of the last settle, with and without a place
    size_t given() const                   { return made; }  // capes since the start: grows when one changes hands
    bool   contains(const Owner* o) const  { return entries.contains(const_cast<Owner*>(o)); }

  private:
    struct Entry {
      size_t   armor = 0;
      uint64_t stamp = 0;
      Item     item;
      };

    const size_t                      limit;
    size_t                            asked = 0;
    size_t                            made  = 0;
    uint64_t                          stamp = 0;
    std::vector<Wish>                 wishes;
    std::unordered_map<Owner*,Entry>  entries;
  };

}
