// What a tick of the world asks of its sleepers and of the regions around the hero, against plain code: the sleeping
// npc's by chunk (world/interestcells.h) and the regions with somebody near (world/nearregions.h). The same answers,
// a chunk's box no larger than its sleepers need, and no heap memory once the containers have grown.
// CPU only: no device, no game data.
#include "world/interestcells.h"
#include "world/nearregions.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <new>
#include <random>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <malloc.h>
#endif

using Tempest::Vec3;

namespace {

std::atomic<bool>   countAllocs{false};
std::atomic<size_t> allocs{0};

void* counted(size_t size, size_t align) {
  if(countAllocs.load(std::memory_order_relaxed))
    allocs.fetch_add(1,std::memory_order_relaxed);
  size = std::max<size_t>(size,1);
#if defined(_WIN32)
  void* p = align>alignof(std::max_align_t) ? _aligned_malloc(size,align) : std::malloc(size);
#else
  void* p = nullptr;
  if(align<=alignof(std::max_align_t))
    p = std::malloc(size);
  else if(posix_memalign(&p,align,size)!=0)
    p = nullptr;
#endif
  if(p==nullptr)
    throw std::bad_alloc();
  return p;
  }

void releaseAligned(void* p) noexcept {
#if defined(_WIN32)
  _aligned_free(p);
#else
  std::free(p);
#endif
  }

struct ScopedAllocCounter final {
  ScopedAllocCounter()  { allocs = 0; countAllocs = true; }
  ~ScopedAllocCounter() { countAllocs = false; }
  size_t count() const  { return allocs; }
  };

size_t assertions = 0;

void require(bool ok, const char* what) {
  ++assertions;
  if(ok)
    return;
  countAllocs = false;
  std::fprintf(stderr,"FAIL: %s\n",what);
  std::exit(EXIT_FAILURE);
  }

using Rng = std::mt19937;
float uniform(Rng& r, float a, float b) { return std::uniform_real_distribution<float>(a,b)(r); }

int32_t pick(Rng& r, int32_t a, int32_t b) { return std::uniform_int_distribution<int32_t>(a,b)(r); }

struct Box final { Vec3 lo, hi; };

bool meet(const Box& a, const Vec3& lo, const Vec3& hi) {
  return a.lo.x<=hi.x && lo.x<=a.hi.x && a.lo.y<=hi.y && lo.y<=a.hi.y && a.lo.z<=hi.z && lo.z<=a.hi.z;
  }

// one sleeper of the plain model
struct Asleep final {
  std::pair<int32_t,int32_t> cell;
  Box                        box;
  InterestCells::Place       place;
  bool                       on = false;
  };

struct Sleepers final {
  explicit Sleepers(size_t n) : all(n) {}

  void sleep(Rng& r, uint32_t id) {
    auto& a = all[id];
    a.cell = {pick(r,-4,3),pick(r,-4,3)};
    const Vec3 at(float(a.cell.first)*1000.f+uniform(r,0.f,1000.f),uniform(r,-300.f,300.f),
                  float(a.cell.second)*1000.f+uniform(r,0.f,1000.f));
    const Vec3 half(uniform(r,20.f,90.f),uniform(r,20.f,90.f),uniform(r,20.f,90.f));
    a.box   = {at-half,at+half};
    a.place = cells.add(a.cell.first,a.cell.second,id,a.box.lo,a.box.hi);
    a.on    = true;
    }
  void wake(uint32_t id) {
    cells.remove(all[id].place,[&](uint32_t other, const InterestCells::Place& at) {
      require(other!=id && all[other].on,"only another sleeper is given the free place");
      all[other].place = at;
      });
    all[id].on = false;
    }
  // the sleepers of the chunks whose exact box meets the area
  std::vector<uint32_t> plain(const Box& area) const {
    std::map<std::pair<int32_t,int32_t>,Box> boxes;
    for(const auto& a:all)
      if(a.on) {
        const auto [it,fresh] = boxes.try_emplace(a.cell,a.box);
        if(!fresh) {
          Box& b = it->second;
          b.lo = Vec3(std::min(b.lo.x,a.box.lo.x),std::min(b.lo.y,a.box.lo.y),std::min(b.lo.z,a.box.lo.z));
          b.hi = Vec3(std::max(b.hi.x,a.box.hi.x),std::max(b.hi.y,a.box.hi.y),std::max(b.hi.z,a.box.hi.z));
          }
        }
    std::vector<uint32_t> out;
    for(uint32_t id=0; id<uint32_t(all.size()); ++id)
      if(all[id].on && meet(boxes.at(all[id].cell),area.lo,area.hi))
        out.push_back(id);
    return out;
    }
  void visit(const Box& area, std::vector<uint32_t>& out) {
    out.clear();
    cells.visit([&](const Vec3& lo, const Vec3& hi) { return meet(area,lo,hi); },[&](uint32_t id) { out.push_back(id); });
    }
  size_t chunks() const {
    std::vector<std::pair<int32_t,int32_t>> c;
    for(const auto& a:all)
      if(a.on)
        c.push_back(a.cell);
    std::sort(c.begin(),c.end());
    return size_t(std::distance(c.begin(),std::unique(c.begin(),c.end())));
    }

  std::vector<Asleep> all;
  InterestCells       cells;
  };

Box anyArea(Rng& r) {
  const Vec3 at(uniform(r,-4500.f,4500.f),uniform(r,-400.f,400.f),uniform(r,-4500.f,4500.f));
  const Vec3 half(uniform(r,5.f,900.f),uniform(r,5.f,200.f),uniform(r,5.f,900.f));
  return {at-half,at+half};
  }

void testCells() {
  Rng                   r(2548);
  Sleepers              s(160);
  std::vector<uint32_t> got;
  size_t                met = 0, empty = 0;
  for(int step=0; step<40000; ++step) {
    const auto id = uint32_t(pick(r,0,int32_t(s.all.size())-1));
    // waves: the world falls asleep, then nearly all of it wakes up
    const bool wantSleep = (step/2000)%2==0 ? pick(r,0,9)<8 : pick(r,0,9)<1;
    if(!s.all[id].on && wantSleep)
      s.sleep(r,id);
    else if(s.all[id].on && !wantSleep)
      s.wake(id);
    if(step%4!=0)
      continue;
    const Box  area = anyArea(r);
    const auto want = s.plain(area);
    s.visit(area,got);
    std::sort(got.begin(),got.end());
    require(got==want,"the sleepers of the chunks of interest");
    require(s.cells.busyCells()==s.chunks(),"only chunks with sleepers are walked");
    ++(want.empty() ? empty : met);
    }
  require(met>1000 && empty>1000,"the areas both meet and miss the sleepers");
  }

// a sleeper at the side leaves: its chunk is no longer in the way there
void testShrink() {
  InterestCells cells;
  size_t        asked = 0, told = 0;
  const auto    visit = [&](float x) {
    asked = told = 0;
    cells.visit([&](const Vec3& lo, const Vec3& hi) { ++asked; return lo.x<=x && x<=hi.x; },[&](uint32_t) { ++told; });
    };
  const auto keep = [](uint32_t,const InterestCells::Place&) {};
  cells.add(0,0,1,Vec3(0,0,0),Vec3(10,10,10));
  cells.add(0,0,2,Vec3(2,2,2),Vec3(8,8,8));
  const auto side = cells.add(0,0,3,Vec3(500,0,0),Vec3(510,10,10));
  visit(505);
  require(asked==1 && told==3,"the box holds all three");
  cells.remove(side,keep);
  visit(505);
  require(asked==2 && told==0,"the box is made exact when it is in the way");
  visit(505);
  require(asked==1 && told==0,"and only once");
  visit(5);
  require(told==2,"the others are still there");
  const auto mid = cells.add(0,0,4,Vec3(3,3,3),Vec3(4,4,4));
  cells.remove(mid,keep);
  visit(5);
  require(asked==1 && told==2,"a sleeper from the middle leaves the box as it is");

  InterestCells again;
  const auto    a = again.add(0,0,1,Vec3(0,0,0),Vec3(1,1,1));
  const auto    b = again.add(0,0,2,Vec3(5,0,0),Vec3(6,1,1));
  again.remove(b,keep);
  again.remove(a,keep);
  require(again.busyCells()==0,"nobody is left");
  again.add(0,0,3,Vec3(20,0,0),Vec3(21,1,1));
  size_t boxes = 0;
  again.visit([&](const Vec3& lo, const Vec3& hi) { ++boxes; return lo.x==20 && hi.x==21; },[](uint32_t id) {
    require(id==3,"the newcomer");
    });
  require(boxes==1,"a chunk begins anew after its last sleeper");
  }

void testCellsMemory() {
  Rng                   r(7);
  Sleepers              s(400);
  std::vector<uint32_t> got;
  got.reserve(s.all.size());
  // every sleeper goes back to the chunk it came from, as npc's at their places do
  for(uint32_t id=0; id<uint32_t(s.all.size()); ++id)
    s.sleep(r,id);
  size_t             told = 0;
  ScopedAllocCounter count;
  for(int step=0; step<20000; ++step) {
    const auto id = uint32_t(pick(r,0,int32_t(s.all.size())-1));
    s.wake(id);
    auto& a = s.all[id];
    a.place = s.cells.add(a.cell.first,a.cell.second,id,a.box.lo,a.box.hi);
    a.on    = true;
    if(step%16==0) {
      s.visit(anyArea(r),got);
      told += got.size();
      }
    }
  const size_t n = count.count();
  require(n==0,"sleep, wake and visit take no memory");
  require(told>0,"the visits met somebody");
  }

// a district of regions along a line, each with somebody in a span of it
struct District final {
  struct Span { int32_t lo = 0, hi = -1; };
  std::vector<Span> spans;
  NearRegions       ready;
  size_t            asked = 0;

  explicit District(size_t n) : spans(n) { ready.reset(n); }
  void set(uint32_t i, Span s) {
    spans[i] = s;
    ready.noteMoved(i);
    }
  bool in(uint32_t i, const NearRegions::Area& a) const {
    return spans[i].lo<=a.hiX && a.loX<=spans[i].hi;
    }
  const std::vector<uint32_t>& update(const NearRegions::Area& a) {
    asked = 0;
    return ready.update(a,[&](uint32_t i) { ++asked; return in(i,a); });
    }
  };

void testRegions() {
  Rng                   r(61);
  District              d(300);
  NearRegions::Area     at{0,10,0,10};
  std::vector<uint32_t> want;
  size_t                some = 0, full = 0;
  const auto            any = [&] { const int32_t lo = pick(r,-100,100); return District::Span{lo,lo+pick(r,-1,12)}; };
  for(int step=0; step<20000; ++step) {
    const int32_t what = pick(r,0,99);
    bool          all  = step==0;
    if(what<5) {
      const auto was = at;
      at.loX = pick(r,-100,100);
      at.hiX = at.loX+pick(r,0,20);
      all |= !(at==was);
      }
    else if(what<7) {
      // a jump of the clock: the workers move everybody and tell nothing one by one
      for(auto& s:d.spans)
        s = any();
      d.ready.noteAllMoved();
      all = true;
      }
    size_t moved = 0;
    if(what>=30) {
      std::vector<uint8_t> once(d.spans.size(),0u);
      for(int32_t i=pick(r,1,6); i>0; --i) {
        const auto id = uint32_t(pick(r,0,int32_t(d.spans.size())-1));
        d.set(id,any());
        moved += once[id]==0;
        once[id] = 1;
        }
      }
    const auto& got = d.update(at);
    want.clear();
    for(uint32_t i=0; i<uint32_t(d.spans.size()); ++i)
      if(d.in(i,at))
        want.push_back(i);
    require(got==want,"the regions around, in the order of their numbers");
    require(d.asked==(all ? d.spans.size() : moved),"only the moved regions are asked again");
    some += !want.empty();
    full += all;
    }
  require(some>1000 && full>200 && full<4000,"the regions come and go");
  // the other side of the area counts too
  at.loZ = -1;
  d.update(at);
  require(d.asked==d.spans.size(),"a new area asks all of them");
  }

void testRegionsMemory() {
  Rng               r(5);
  District          d(4096);
  NearRegions::Area at{0,40,0,10};
  for(auto& s:d.spans)
    s = {0,1};
  d.update(at);
  size_t             around = 0;
  ScopedAllocCounter count;
  for(int step=0; step<5000; ++step) {
    for(int k=0; k<8; ++k) {
      const int32_t lo = pick(r,0,400);
      d.set(uint32_t(pick(r,0,int32_t(d.spans.size())-1)),{lo,lo+4});
      }
    if(step%50==0)
      at.loX = pick(r,0,300), at.hiX = at.loX+40;
    around += d.update(at).size();
    }
  const size_t n = count.count();
  require(n==0,"the ready list takes no memory");
  require(around>0,"there was somebody around");
  }

volatile size_t sink = 0;

template<class F>
double nanos(size_t rounds, F&& f) {
  const auto start = std::chrono::steady_clock::now();
  for(size_t i=0; i<rounds; ++i)
    f(i);
  return std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/double(rounds);
  }

// to read, without thresholds
void bench() {
  Rng               r(9);
  District          d(4096);
  NearRegions::Area at{0,40,0,10};
  for(uint32_t i=0; i<uint32_t(d.spans.size()); ++i)
    d.set(i,{1000+pick(r,0,400),2000});
  const double every = nanos(2000,[&](size_t) {
    size_t n = 0;
    for(uint32_t i=0; i<uint32_t(d.spans.size()); ++i)
      n += d.in(i,at);
    sink = sink+n;
    });
  const double ready = nanos(200000,[&](size_t i) {
    d.ready.noteMoved(uint32_t(i%d.spans.size()));
    sink = sink+d.update(at).size();
    });
  std::printf("4096 regions out in the wild: every one %.0f ns, ready list %.1f ns\n",every,ready);

  // one crowded chunk
  constexpr uint32_t Crowd = 2000;
  std::vector<uint32_t>             plain;
  std::vector<InterestCells::Place> place(Crowd);
  InterestCells                     cells;
  for(uint32_t i=0; i<Crowd; ++i) {
    plain.push_back(i);
    place[i] = cells.add(0,0,i,Vec3(0,0,0),Vec3(1,1,1));
    }
  const double erase = nanos(20000,[&](size_t i) {
    const auto id = uint32_t(i*7919%Crowd);
    std::erase(plain,id);
    plain.push_back(id);
    });
  const double swap = nanos(200000,[&](size_t i) {
    const auto id = uint32_t(i*7919%Crowd);
    cells.remove(place[id],[&](uint32_t other, const InterestCells::Place& p) { place[other] = p; });
    place[id] = cells.add(0,0,id,Vec3(0,0,0),Vec3(1,1,1));
    });
  sink = sink+plain.size();
  std::printf("wake and sleep in a chunk of %u: erase %.0f ns, swap %.1f ns\n",Crowd,erase,swap);
  }

}

void* operator new  (size_t n)                                  { return counted(n,0); }
void* operator new[](size_t n)                                  { return counted(n,0); }
void* operator new  (size_t n, std::align_val_t a)              { return counted(n,size_t(a)); }
void* operator new[](size_t n, std::align_val_t a)              { return counted(n,size_t(a)); }
void  operator delete  (void* p) noexcept                       { std::free(p); }
void  operator delete[](void* p) noexcept                       { std::free(p); }
void  operator delete  (void* p, size_t) noexcept               { std::free(p); }
void  operator delete[](void* p, size_t) noexcept               { std::free(p); }
void  operator delete  (void* p, std::align_val_t) noexcept     { releaseAligned(p); }
void  operator delete[](void* p, std::align_val_t) noexcept     { releaseAligned(p); }
void  operator delete  (void* p, size_t, std::align_val_t) noexcept { releaseAligned(p); }
void  operator delete[](void* p, size_t, std::align_val_t) noexcept { releaseAligned(p); }

int main() {
  testCells();
  testShrink();
  testCellsMemory();
  testRegions();
  testRegionsMemory();
  bench();
  std::printf("PASS: gothic-interest-cells-contract, %zu assertions\n",assertions);
  return 0;
  }
