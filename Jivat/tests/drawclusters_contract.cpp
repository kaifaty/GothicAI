#include "graphics/drawclusters.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

// CPU state only: no device is constructed, so an access to the GPU fails through Resources::device.
namespace {
  constexpr uint32_t NoInstance = uint32_t(-1);

  void require(bool condition, const char* message) {
    if(condition) return;
    std::fprintf(stderr,"FAIL: %s\n",message);
    std::exit(EXIT_FAILURE);
    }

  struct Block {
    uint32_t first = 0;
    uint32_t count = 0;
    };

  // The free ranges below the end, recomputed from the owned entries.
  std::vector<Block> holes(const std::vector<bool>& used, uint32_t end) {
    std::vector<Block> ret;
    for(uint32_t i=0; i<end; ++i) {
      if(used[i])
        continue;
      if(ret.empty() || ret.back().first+ret.back().count!=i)
        ret.push_back({i,0});
      ++ret.back().count;
      }
    return ret;
    }

  void bestFit() {
    RangeAllocator r;
    // free ranges of 8, 3, 5 and 9 entries, kept apart by single live ones
    const uint32_t sizes[] = {8,3,5,9};
    uint32_t first[4] = {};
    for(size_t i=0; i<4; ++i) {
      first[i] = r.alloc(sizes[i]);
      r.alloc(1);
      }
    const uint32_t end = r.end();
    for(size_t i=0; i<4; ++i)
      r.free(first[i], sizes[i]);
    require(r.holes().size()==4, "live entries keep the free ranges apart");
    require(r.alloc(4)==first[2], "four entries take the range of five, not the last that fits");
    require(r.alloc(3)==first[1], "an exact range is taken whole");
    require(r.alloc(6)==first[0], "six entries take the range of eight, not of nine");
    require(r.alloc(9)==first[3], "the large range is still whole for a large request");
    require(r.end()==end, "nothing grew while a range fitted");
    }

  void merging() {
    RangeAllocator r;
    uint32_t id[5] = {};
    for(auto& i:id)
      i = r.alloc(4);
    r.free(id[0],4);
    r.free(id[2],4);
    require(r.holes().size()==2, "ranges with a live one between them stay apart");
    r.free(id[1],4);
    require(r.holes().size()==1 && r.holes().begin()->first==0 && r.holes().begin()->second==12,
            "a range between two free ones joins both");
    r.free(id[4],4);
    require(r.end()==16, "a free tail lowers the end");
    r.free(id[3],4);
    require(r.end()==0 && r.holes().empty(), "everything freed leaves no range");
    r.free(0,0);
    require(r.end()==0 && r.holes().empty(), "an empty range is not kept");
    }

  // Random traffic against the owned entries: no overlap, the best fit, merged ranges, no leak.
  void randomTraffic() {
    std::mt19937 rng(2542);
    RangeAllocator     r;
    std::vector<bool>  used(1u<<16);
    std::vector<Block> live;
    const auto fill = [&](Block b, bool v) {
      for(uint32_t i=0; i<b.count; ++i) {
        require(used[b.first+i]!=v, v ? "an allocated range overlaps a live one" : "a freed entry was not live");
        used[b.first+i] = v;
        }
      };
    for(size_t step=0; step<4000; ++step) {
      if(live.empty() || (live.size()<400 && rng()%2==0)) {
        const uint32_t count = rng()%2==0 ? 1 : 1+uint32_t(rng()%40);
        const uint32_t end   = r.end();
        uint32_t want = end, fit = uint32_t(-1);
        for(auto& h:holes(used,end))
          if(h.count>=count && h.count<fit) {
            fit  = h.count;
            want = h.first;
            }
        const Block b = {r.alloc(count), count};
        require(b.first==want, "the smallest free range that fits, else the end");
        fill(b,true);
        live.push_back(b);
        } else {
        const size_t at = rng()%live.size();
        r.free(live[at].first, live[at].count);
        fill(live[at],false);
        live[at] = live.back();
        live.pop_back();
        }
      require(r.end()==0 || used[r.end()-1], "the last entry below the end is live");
      const auto expect = holes(used,r.end());
      require(expect.size()==r.holes().size(), "neighbouring free ranges are merged");
      auto it = r.holes().begin();
      for(auto& h:expect) {
        require(it->first==h.first && it->second==h.count, "the free ranges are the entries nobody owns");
        ++it;
        }
      }
    for(auto& b:live)
      r.free(b.first,b.count);
    require(r.end()==0 && r.holes().empty(), "no range leaks");
    }

  uint32_t alloc(DrawClusters& dc, uint32_t count, uint32_t bucket) {
    std::vector<PackedMesh::Cluster> cx(count);
    for(auto& c:cx)
      c.r = float(bucket);
    return dc.alloc(cx.data(), 0, count, bucket, 0, {}, NoInstance);
    }

  void clusterIds() {
    DrawClusters dc;
    const uint32_t mid  = alloc(dc,5,1), a = alloc(dc,1,2);
    const uint32_t wide = alloc(dc,9,3), b = alloc(dc,1,4);
    const size_t   size = dc.size();
    require(size==16, "ids are dense");
    const uint32_t gen = dc.history(mid);

    dc.free(mid,5);
    dc.free(wide,9);
    require(dc[mid].r<0 && dc[wide+8].r<0, "freed clusters are never drawn");
    const uint32_t four = alloc(dc,4,5);
    require(four==mid, "four clusters take the range of five and leave the range of nine whole");
    require(dc.history(four)!=gen, "a reused id starts a new history");
    require(alloc(dc,9,6)==wide, "the range of nine is reused whole");
    require(dc.size()==size, "the buffer does not grow while a range fits");
    require(dc[a].bucketId==2 && dc[b].bucketId==4, "neighbours are untouched");

    // The freed tail and what grows over it.
    dc.free(b,1);
    dc.free(wide,9);
    require(dc.size()==size && dc[size-1].r<0, "a freed tail stays addressable and is not drawn");
    const uint32_t big = alloc(dc,20,7);
    require(big==wide && dc.size()==wide+20, "a larger range starts in the freed tail");
    for(uint32_t i=0; i<20; ++i)
      require(dc[big+i].bucketId==7 && dc[big+i].firstMeshlet==i, "every cluster of the grown range is written");
    dc.setHistoryStatic(big+19);
    require((dc.history(big+19) & DrawClusters::HistoryStatic)!=0, "the history covers the grown range");
    }
}

int main() {
  bestFit();
  merging();
  randomTraffic();
  clusterIds();
  std::puts("drawclusters contract: ok");
  return 0;
  }
