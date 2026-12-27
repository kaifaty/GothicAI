// The lookups of the renderer's CPU side against the plain code they replaced: the lights near a place and the lights
// that keep moving (graphics/lightgrid.h), the velocity of the actors in the grass (graphics/grass/grassbend.h), the
// free places of a particle bucket (graphics/pfx/pfxslots.h). The same answers in the same order, and no heap memory
// once the containers have grown. CPU only: no device, no game data.
#include "graphics/grass/grassbend.h"
#include "graphics/lightgrid.h"
#include "graphics/pfx/pfxslots.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <random>
#include <unordered_map>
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

struct Lamp final {
  Vec3  pos;
  float range = 0; // 0: off
  };

// LightGroup's grid as it was: a map of vectors, the lights already told in a list
struct PlainGrid final {
  struct Entry { float x = 0, z = 0, maxR = 0; bool loose = false; };
  std::unordered_map<uint64_t,std::vector<uint32_t>> cells;
  std::vector<Entry>    entries;
  std::vector<uint32_t> loose;
  bool                  dirty = true;

  static int32_t  coord(float cm) { return int32_t(std::floor(cm*(1.f/1024.f))); }
  static uint64_t key(int32_t x, int32_t z) { return (uint64_t(uint32_t(x))<<32)|uint64_t(uint32_t(z)); }

  void build(const std::vector<Lamp>& lamps, float pad) {
    cells.clear();
    loose.clear();
    entries.assign(lamps.size(),Entry{});
    for(size_t i=0; i<lamps.size(); ++i) {
      if(lamps[i].range<=0.f)
        continue;
      const float r = lamps[i].range+pad;
      const Vec3  c = lamps[i].pos;
      entries[i] = {c.x,c.z,r,false};
      for(int32_t z=coord(c.z-r); z<=coord(c.z+r); ++z)
        for(int32_t x=coord(c.x-r); x<=coord(c.x+r); ++x)
          cells[key(x,z)].push_back(uint32_t(i));
      }
    dirty = false;
    }
  void moved(size_t id, const Vec3& at, float range) {
    if(dirty)
      return;
    if(id>=entries.size()) {
      dirty = true;
      return;
      }
    if(range<=0.f)
      return;
    auto& e = entries[id];
    if(e.loose || (std::abs(at.x-e.x)+range<=e.maxR && std::abs(at.z-e.z)+range<=e.maxR))
      return;
    e.loose = true;
    loose.push_back(uint32_t(id));
    if(loose.size()>64)
      dirty = true;
    }
  void visit(const Vec3& at, float reach, std::vector<uint32_t>& out) const {
    uint32_t              seen[64], seenCount = 0;
    std::vector<uint32_t> seenMore;
    auto test = [&](uint32_t id) {
      if(std::find(seen,seen+seenCount,id)!=seen+seenCount || std::find(seenMore.begin(),seenMore.end(),id)!=seenMore.end())
        return;
      if(seenCount<64)
        seen[seenCount++] = id; else
        seenMore.push_back(id);
      out.push_back(id);
      };
    for(int32_t z=coord(at.z-reach); z<=coord(at.z+reach); ++z)
      for(int32_t x=coord(at.x-reach); x<=coord(at.x+reach); ++x)
        if(const auto it=cells.find(key(x,z)); it!=cells.end())
          for(uint32_t id:it->second)
            test(id);
    for(uint32_t id:loose)
      test(id);
    }
  };

void build(LightGrid& g, const std::vector<Lamp>& lamps, float pad) {
  g.begin(lamps.size());
  for(size_t i=0; i<lamps.size(); ++i)
    if(lamps[i].range>0.f)
      g.place(i,lamps[i].pos,lamps[i].range+pad);
  g.finish();
  }

std::vector<Lamp> town(Rng& rng, size_t n, float half) {
  std::vector<Lamp> lamps(n);
  for(auto& l:lamps)
    l = {Vec3(uniform(rng,-half,half),uniform(rng,-500,500),uniform(rng,-half,half)),
         rng()%8==0 ? 0.f : uniform(rng,50,2000)};
  return lamps;
  }

void testGrid() {
  constexpr float Pad = 32.f;
  Rng       rng(1);
  LightGrid grid;
  std::vector<uint32_t> got, want;
  size_t found = 0, looseFound = 0, rebuilt = 0;

  grid.visit(Vec3(),1000.f,[&](uint32_t){ require(false,"a grid that was never built knows no lights"); });
  require(grid.isDirty(),"a new grid is to be built");

  // one grid built again and again, larger and smaller: nothing of the last lights stays
  for(size_t n : {size_t(300),size_t(0),size_t(1),size_t(40),size_t(1500),size_t(7),size_t(300)}) {
    auto      lamps = town(rng,n,n>1000 ? 30000.f : 5000.f);
    PlainGrid plain;
    plain.build(lamps,Pad);
    build(grid,lamps,Pad);
    require(!grid.isDirty(),"a built grid is clean");
    for(int step=0; step<400; ++step) {
      if(n>0 && step%2==1) {
        const size_t id = rng()%n;
        auto&        l  = lamps[id];
        if(rng()%4==0)
          l.range = rng()%3==0 ? 0.f : uniform(rng,50,2000); // a light put out, lit again or grown
        l.pos += Vec3(uniform(rng,-60,60),0,uniform(rng,-60,60));
        plain.moved(id,l.pos,l.range);
        grid .moved(id,l.pos,l.range);
        }
      require(plain.dirty==grid.isDirty(),"both grids ask to be built again at the same time");
      if(grid.isDirty()) {
        plain.build(lamps,Pad);
        build(grid,lamps,Pad);
        ++rebuilt;
        }
      const Vec3  at(uniform(rng,-6000,6000),0,uniform(rng,-6000,6000));
      const float reach = step%5==0 ? 0.f : step%7==0 ? 9000.f : uniform(rng,0,1500);
      got.clear();
      want.clear();
      grid.visit(at,reach,[&](uint32_t id){ got.push_back(id); });
      plain.visit(at,reach,want);
      require(got==want,"the same lights in the same order, each once");
      found += got.size();
      for(uint32_t id:got)
        looseFound += plain.entries[id].loose;
      }
    if(n>0) {
      grid.moved(n,Vec3(),100.f);
      require(grid.isDirty(),"a light the grid does not know asks for a new one");
      }
    }
  require(found>20000 && looseFound>500 && rebuilt>0,"the questions found lights, moved ones too");

  // a light that was out when the grid was built has no cells; lit, it is told wherever one asks, round 0 as well
  build(grid,{{Vec3(300,0,300),0.f},{Vec3(5,0,5),100.f}},Pad);
  grid.moved(0,Vec3(300,0,300),400.f);
  got.clear();
  grid.visit(Vec3(0,0,0),200.f,[&](uint32_t id){ got.push_back(id); });
  require(got==std::vector<uint32_t>({1,0}),"a light lit after the build is not lost");

  // the first build takes memory, the next ones and the questions do not
  const auto lamps = town(rng,1200,20000.f);
  build(grid,lamps,Pad);
  size_t sum = 0;
  {
    ScopedAllocCounter counter;
    for(int i=0; i<20; ++i)
      build(grid,lamps,Pad);
    for(int i=0; i<200; ++i)
      grid.visit(lamps[size_t(i)].pos,3000.f,[&](uint32_t id){ sum += id; });
    require(counter.count()==0,"building again and asking take no memory");
  }
  require(sum>0,"the counted questions found lights");
  }

// LightGroup::tick as it was: every light, every tick
struct PlainMoves final {
  std::vector<uint8_t> streak, moved;
  size_t advance() {
    size_t turned = 0;
    for(size_t i=0; i<streak.size(); ++i) {
      const uint8_t prev = streak[i];
      uint8_t       next = prev;
      if(moved[i]!=0) {
        next = prev==0 ? 16 : 32;
        moved[i] = 0;
        }
      else if(prev>0)
        next = uint8_t(prev-1);
      streak[i] = next;
      turned += (next>16)!=(prev>16);
      }
    return turned;
    }
  };

void testMoves() {
  Rng        rng(2);
  PlainMoves plain;
  LightMoves moves;
  size_t     turned = 0, listed = 0;
  auto push = [&] { plain.streak.push_back(0); plain.moved.push_back(0); moves.push(); };
  for(int i=0; i<200; ++i)
    push();
  for(int tick=0; tick<4000; ++tick) {
    // a dozen carried torches, a rare move of any other light, a quiet stretch
    if((tick/300)%3!=2)
      for(int k=0; k<6; ++k) {
        const size_t id = rng()%3==0 ? rng()%plain.streak.size() : rng()%12;
        plain.moved[id] = 1;
        moves.moved(id);
        }
    if(rng()%20==0)
      push();
    if(rng()%20==0) {
      plain.streak.pop_back();
      plain.moved .pop_back();
      moves.pop();
      }
    if(rng()%10==0) {
      const size_t id = rng()%16;
      plain.streak[id] = plain.moved[id] = 0;
      moves.reset(id);
      }
    if(rng()%50==0) { // the last light moves and goes, and another comes in its place
      const size_t last = plain.streak.size()-1;
      moves.moved(last);
      moves.pop();
      moves.push();
      plain.streak[last] = plain.moved[last] = 0;
      }
    const size_t want = plain.advance();
    require(moves.advance()==want,"as many lights turn volatile or still");
    size_t alive = 0;
    for(size_t i=0; i<plain.streak.size(); ++i) {
      require(moves.isVolatile(i)==(plain.streak[i]>16),"the same lights are volatile");
      alive += plain.streak[i]>0;
      }
    require(moves.listedCount()==alive,"only the lights within their window cost a tick");
    turned += want;
    listed += alive;
    }
  require(turned>100 && listed>1000,"lights turned both ways");
  moves.moved(plain.streak.size()+5); // out of range: ignored, as before
  for(int i=0; i<40; ++i)
    moves.advance();
  require(moves.listedCount()==0,"at rest nothing is walked");
  }

// GrassBendField::prepare as it was: a map built anew every frame
struct PlainTrack final {
  std::unordered_map<uint64_t,Vec3> prev;
  void update(const GrassBend::ActorInput* in, uint32_t n, float dtSec, GrassBend::ActorGpu* out) {
    std::unordered_map<uint64_t,Vec3> next;
    for(uint32_t i=0; i<n; ++i) {
      const auto& src = in[i];
      float vx = 0.f, vz = 0.f, spd = 0.f;
      if(src.id!=0u && dtSec>1e-4f)
        if(const auto it=prev.find(src.id); it!=prev.end()) {
          const float dx = src.x-it->second.x, dz = src.z-it->second.z, dist = std::hypot(dx,dz);
          if(dist<400.f) {
            vx  = dx/dtSec;
            vz  = dz/dtSec;
            spd = dist/dtSec;
            }
          }
      if(src.id!=0u)
        next[src.id] = Vec3(src.x,src.y,src.z);
      out[i] = {{src.x,src.y,src.z,std::clamp(src.radiusCm,35.f,160.f)},{vx,spd,vz,1.f}};
      }
    for(uint32_t i=n; i<GrassBend::MaxActors; ++i)
      out[i] = {};
    if(dtSec>0.f || prev.empty())
      prev = std::move(next);
    }
  };

void testTrack() {
  Rng                   rng(3);
  GrassBend::ActorTrack track;
  PlainTrack            plain;
  std::array<GrassBend::ActorInput,GrassBend::MaxActors> in;
  std::array<GrassBend::ActorGpu,  GrassBend::MaxActors> got, want;
  size_t moving = 0, taken = 0;
  for(auto& a:in)
    a = {1+rng()%20,uniform(rng,-500,500),0,uniform(rng,-500,500),uniform(rng,10,200)};
  for(int frame=0; frame<5000; ++frame) {
    const uint32_t n = frame%11==0 ? 0u : uint32_t(rng()%(GrassBend::MaxActors+1));
    for(auto& a:in) {
      const float step = rng()%30==0 ? 900.f : 12.f; // a teleport now and then
      a.x += uniform(rng,-step,step);
      a.z += uniform(rng,-step,step);
      if(rng()%25==0)
        a.id = rng()%20; // another actor, none (0), or one that is already there
      }
    std::shuffle(in.begin(),in.end(),rng);
    const float dt = frame%9==0 ? 0.f : frame%13==0 ? 5e-5f : uniform(rng,0.004f,0.05f);
    if(frame%97==0) {
      track.clear();
      plain.prev.clear();
      }
    got.fill({{9,9,9,9},{9,9,9,9}});
    want = got;
    plain.update(in.data(),n,dt,want.data());
    {
      ScopedAllocCounter counter;
      track.update(in.data(),n,dt,got.data());
      taken += counter.count();
    }
    require(std::memcmp(got.data(),want.data(),sizeof(got))==0,"the same records of the actors, to the bit");
    for(const auto& a:got)
      moving += a.velPad[1]>0.f;
    }
  require(moving>5000,"actors moved");
  require(taken==0,"the grass takes no memory for its actors");
  }

// A bucket's places as they were: each search from 0
void testPlaces() {
  Rng               rng(4);
  std::vector<bool> taken;
  PfxSlots::Lowest  lowest;
  size_t            reused = 0, shrunk = 0;
  for(int step=0; step<60000; ++step) {
    const bool grow = (step/2000)%2==0;
    if(rng()%8<(grow ? 5u : 1u)) {
      const size_t want = size_t(std::find(taken.begin(),taken.end(),false)-taken.begin());
      const size_t got  = lowest.take(taken.size(),[&](size_t i){ return !taken[i]; });
      require(got==want,"the lowest free place, or none");
      if(got==taken.size())
        taken.push_back(true);
      else {
        taken[got] = true;
        ++reused;
        }
      }
    else if(!taken.empty()) {
      const size_t i = rng()%taken.size();
      if(taken[i]) {
        taken[i] = false;
        lowest.release(i);
        }
      }
    if(rng()%4==0)
      while(!taken.empty() && !taken.back()) { // PfxBucket::shrink
        taken.pop_back();
        ++shrunk;
        }
    }
  require(reused>1000 && shrunk>200,"places were used again and given back");
  }

// PfxBucket::tickEmit as it was
template<class Spawn>
void plainEmit(const std::vector<uint16_t>& life, uint64_t emited, Spawn spawn) {
  size_t lastI = 0;
  for(size_t id=1; emited>0; ++id) {
    const size_t i = id%life.size();
    if(life[i]==0) {
      --emited;
      lastI = i;
      spawn(i);
      }
    else if(lastI==i)
      return;
    }
  }

void testBirths() {
  Rng    rng(5);
  size_t births = 0, full = 0, stillborn = 0;
  for(size_t size : {size_t(1),size_t(2),size_t(3),size_t(8),size_t(61),size_t(400)}) {
    std::vector<uint16_t> a(size), b(size);
    std::vector<size_t>   orderA, orderB;
    PfxSlots::Births      state;
    for(int step=0; step<3000; ++step) {
      const uint64_t count = rng()%5==0 ? size*2 : rng()%4;
      const uint32_t seed  = uint32_t(rng());
      orderA.clear();
      orderB.clear();
      Rng ra(seed), rb(seed);
      // now and then a particle is born without life (PfxBucket::init with a short lifetime)
      plainEmit(a,count,[&](size_t i){ a[i] = uint16_t(ra()%10==0 ? 0 : 1+ra()%20); orderA.push_back(i); });
      state.emit(size,count,[&](size_t i){ return b[i]!=0; },
                 [&](size_t i){ b[i] = uint16_t(rb()%10==0 ? 0 : 1+rb()%20); orderB.push_back(i); stillborn += b[i]==0; });
      require(orderA==orderB && a==b,"the same places in the same order");
      births += orderB.size();
      full   += std::find(b.begin(),b.end(),0)==b.end();
      for(size_t i=0; i<size; ++i)
        if(b[i]!=0) {
          --a[i];
          if(--b[i]==0)
            state.died(i,size);
          }
      }
    }
  require(births>100000 && full>100 && stillborn>1000,"blocks were filled, and some births gave no life");
  }

template<class F>
double nsPer(size_t n, F&& f) {
  double best = 1e30;
  for(int round=0; round<9; ++round) {
    const auto from = std::chrono::steady_clock::now();
    f();
    best = std::min(best,std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-from).count()/double(n));
    }
  return best;
  }

// Numbers for the reader, no thresholds: the machine may be busy
void bench() {
  Rng        rng(6);
  const auto lamps = town(rng,1200,20000.f);
  LightGrid  grid;
  PlainGrid  plain;
  size_t     sink = 0;
  std::printf("BENCH build of a grid over 1200 lights: %.0f -> %.0f us\n",
              nsPer(1000,[&]{ plain.build(lamps,32.f); }), nsPer(1000,[&]{ build(grid,lamps,32.f); }));
  std::vector<uint32_t> found;
  std::printf("BENCH lights near a place: %.0f -> %.0f ns\n",
              nsPer(1200,[&]{ for(auto& l:lamps) { found.clear(); plain.visit(l.pos,300.f,found); sink += found.size(); } }),
              nsPer(1200,[&]{ for(auto& l:lamps) grid.visit(l.pos,300.f,[&](uint32_t id){ sink += id; }); }));
  PlainMoves pm;
  LightMoves lm;
  pm.streak.resize(1200);
  pm.moved .resize(1200);
  for(int i=0; i<1200; ++i)
    lm.push();
  std::printf("BENCH tick of 1200 lights, 2 of them moving: %.0f -> %.0f ns\n",
              nsPer(1000,[&]{ for(int i=0; i<1000; ++i) { pm.moved[7] = pm.moved[900] = 1; sink += pm.advance(); } }),
              nsPer(1000,[&]{ for(int i=0; i<1000; ++i) { lm.moved(7); lm.moved(900); sink += lm.advance(); } }));
  std::array<GrassBend::ActorInput,GrassBend::MaxActors> in;
  std::array<GrassBend::ActorGpu,  GrassBend::MaxActors> out;
  for(size_t i=0; i<in.size(); ++i)
    in[i] = {i+1,float(i)*50.f,0.f,0.f,75.f};
  PlainTrack            pt;
  GrassBend::ActorTrack at;
  std::printf("BENCH 16 actors in the grass: %.0f -> %.0f ns\n",
              nsPer(1000,[&]{ for(int i=0; i<1000; ++i) { in[0].x += 1.f; pt.update(in.data(),16,0.016f,out.data()); } }),
              nsPer(1000,[&]{ for(int i=0; i<1000; ++i) { in[0].x += 1.f; at.update(in.data(),16,0.016f,out.data()); } }));
  std::vector<uint16_t> life(400,1);
  PfxSlots::Births      state;
  std::printf("BENCH one birth in a block of 400, 300 alive: %.0f -> %.0f ns (checksum %zu)\n",
              nsPer(1000,[&]{ for(int i=0; i<1000; ++i) { life[300] = 0; plainEmit(life,1,[&](size_t k){ life[k] = 1; sink += k; }); } }),
              nsPer(1000,[&]{ for(int i=0; i<1000; ++i) { life[300] = 0; state.died(300,400);
                                state.emit(400,1,[&](size_t k){ return life[k]!=0; },[&](size_t k){ life[k] = 1; sink += k; }); } }),
              sink);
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
  testGrid();
  testMoves();
  testTrack();
  testPlaces();
  testBirths();
  bench();
  std::printf("PASS: gothic-render-lookup-contract, %zu assertions\n",assertions);
  return 0;
  }
