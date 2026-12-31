#include "graphics/buckettextures.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <vector>

// CPU state only: the textures are addresses that nothing reads.
namespace {
  using Texture = BucketTextures::Texture;
  using Maps    = BucketTextures::Maps;
  using Slots   = std::array<std::vector<const Texture*>,BucketTextures::Count>;

  void require(bool condition, const char* message) {
    if(condition) return;
    std::fprintf(stderr,"FAIL: %s\n",message);
    std::exit(EXIT_FAILURE);
    }

  const Texture* texture(uint32_t i) { return reinterpret_cast<const Texture*>(uintptr_t(i+1)*64u); }

  struct Bucket {
    std::array<const Texture*,BucketTextures::Count> own = {};
    std::vector<std::vector<Maps>>                   runs;
    std::vector<BucketTextures::RunRef>              refs;
    };

  // The whole table against what the live buckets ask for, as a rebuild from nothing would write it.
  void check(const BucketTextures& table, const std::vector<Bucket>& buckets) {
    Slots expected;
    for(size_t a=0; a<expected.size(); ++a)
      expected[a].resize(table[a].size());
    std::map<std::vector<Maps>,uint32_t> placed;
    std::set<uint32_t>                   taken;
    for(size_t id=0; id<buckets.size(); ++id) {
      const auto& b = buckets[id];
      for(size_t a=0; a<expected.size(); ++a)
        expected[a][id] = b.own[a];
      for(size_t r=0; r<b.runs.size(); ++r) {
        const uint32_t first = table.firstSlot(b.refs[r]);
        const auto [it, added] = placed.emplace(b.runs[r],first);
        require(it->second==first, "equal runs of two buckets must share their slots");
        if(!added)
          continue;
        for(uint32_t i=0; i<b.runs[r].size(); ++i) {
          require(first+i>=buckets.size() && first+i<table[0].size(), "a run must stay between the buckets and the end");
          require(taken.insert(first+i).second, "two different runs must not overlap");
          for(size_t a=0; a<3; ++a)
            expected[a][first+i] = b.runs[r][i][a];
          }
        }
      }
    std::map<const Texture*,std::set<BucketTextures::Slot>> users;
    for(uint8_t a=0; a<expected.size(); ++a) {
      require(table[a]==expected[a], "the kept slots must equal those of a full rebuild");
      for(uint32_t i=0; i<expected[a].size(); ++i)
        if(expected[a][i]!=nullptr)
          users[expected[a][i]].emplace(a,i);
      }
    for(uint32_t i=0; i<64; ++i) {
      const auto& list = table.users(texture(i));
      require(std::set<BucketTextures::Slot>(list.begin(),list.end())==users[texture(i)] && list.size()==users[texture(i)].size(),
              "the users of a texture must be exactly the slots that hold it");
      }
    }

  void churn(uint32_t seed) {
    std::mt19937 rnd(seed);
    const auto   random = [&](uint32_t n) { return uint32_t(rnd()%n); };
    BucketTextures        table;
    std::vector<Bucket>   buckets;
    std::vector<uint32_t> freed;
    // the descriptors of the frames in flight: each follows the changes only when its turn comes
    std::array<Slots,3>                                    banks;
    std::array<std::vector<BucketTextures::Slot>,3>        pending;
    size_t capacity = 0, resets = 0;

    const auto fill = [&](Bucket& b) {
      for(auto& t : b.own)
        t = random(5)==0 ? nullptr : texture(random(64));
      b.runs.clear();
      for(uint32_t n=random(3); n>0; --n) {
        std::vector<Maps> run(1+random(4));
        const uint32_t base = random(12); // few enough for the runs to repeat
        for(uint32_t i=0; i<run.size(); ++i)
          run[i] = {texture(base+i),texture(base),i%2==0 ? nullptr : texture(base+1)};
        b.runs.push_back(std::move(run));
        }
      };
    const auto place = [&](uint32_t id) {
      auto& b = buckets[id];
      table.setBucket(id,b.own);
      for(const auto& run : b.runs)
        b.refs.push_back(table.acquire(run));
      };

    for(uint32_t step=0; step<400; ++step) {
      std::set<uint32_t> dirty;
      // a chunk leaves
      for(uint32_t n=random(step%7==0 ? 60 : 8); n>0 && !buckets.empty(); --n) {
        const uint32_t id = random(uint32_t(buckets.size()));
        if(std::find(freed.begin(),freed.end(),id)!=freed.end())
          continue;
        buckets[id].own = {};
        buckets[id].runs.clear();
        freed.push_back(id);
        dirty.insert(id);
        }
      // another one comes, into the freed indices first
      for(uint32_t n=random(step%5==0 ? 80 : 8); n>0; --n) {
        uint32_t id = uint32_t(buckets.size());
        if(!freed.empty()) {
          id = freed.back();
          freed.pop_back();
          } else {
          buckets.emplace_back();
          }
        fill(buckets[id]);
        dirty.insert(id);
        }

      const auto update = [&] {
        for(const uint32_t id : dirty) {
          for(const auto* run : buckets[id].refs)
            table.release(run);
          buckets[id].refs.clear();
          }
        for(const uint32_t id : dirty)
          place(id);
        };
      const auto reset = [&] {
        table.reset(buckets.size(),true);
        ++resets;
        for(uint32_t id=0; id<buckets.size(); ++id) {
          buckets[id].refs.clear();
          dirty.insert(id);
          }
        };
      const bool fitted = table.fits(buckets.size());
      if(!fitted)
        reset();
      update();
      if(!table.fits(buckets.size())) {
        reset();
        update();
        }
      require(table.fits(buckets.size()), "a reset must make room for every bucket and run");
      require(table[0].size()>=capacity, "the arrays must never shrink");
      check(table,buckets);

      for(uint32_t id : dirty)
        require(std::find(table.changed.begin(),table.changed.end(),BucketTextures::Slot(0,id))!=table.changed.end(),
                "a rewritten bucket must be listed even if its addresses are the same");
      for(size_t i=0; i<banks.size(); ++i)
        pending[i].insert(pending[i].end(),table.changed.begin(),table.changed.end());
      table.changed.clear();
      auto& bank = banks[step%banks.size()];
      auto& todo = pending[step%banks.size()];
      if(capacity!=table[0].size()) {
        capacity = table[0].size();
        for(auto& i : banks)
          i = Slots();
        }
      for(size_t a=0; a<bank.size(); ++a) {
        if(bank[a].size()!=table[a].size())
          bank[a] = table[a];
        }
      for(const auto& [a,i] : todo)
        bank[a][i] = table[a][i];
      todo.clear();
      for(size_t a=0; a<bank.size(); ++a)
        require(bank[a]==table[a], "the changes since a bank's last turn must bring it up to date");
      }
    require(resets<8, "steady churn must not reset the table");
    }

  void withoutMaterialMaps() {
    BucketTextures table;
    table.reset(1,false);
    table.setBucket(0,{texture(1),nullptr,nullptr,nullptr});
    const auto run = table.acquire({{texture(2),nullptr,nullptr}});
    require(table[0][0]==texture(1) && table[0][table.firstSlot(run)]==texture(2) &&
            table[1].empty() && table[2].empty() && table[3].empty(),
            "without material maps only the first array has slots");
    }
  }

int main() {
  for(uint32_t seed=1; seed<=24; ++seed)
    churn(seed);
  withoutMaterialMaps();
  std::puts("bucket textures contract: OK");
  return 0;
  }
