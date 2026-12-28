// The worker pool (common/utils/workers): the grain of JIVAT_WORKERS_GRAIN, short arrays on the caller and
// the serial mode. No engine or game data. The grain is read once at the first dispatch and the serial mode is set
// before it, so each case runs in its own process; this one forks before it touches the pool.
#include "utils/workers.h"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
const size_t sizes[] = {0,1,127,128,129,1053,5000};

void require(bool ok, const std::string& what) {
  if(!ok)
    throw std::runtime_error(what);
  }

// The threads one parallelFor of n elements may run on: the caller, and the pool when more than one task.
size_t threadBound(size_t n, size_t grain) {
  if(n<=128)
    return 1;
  size_t tasks = (n+grain-1)/grain-1;
  tasks = std::min<size_t>(tasks,Workers::maxThreads());
  return tasks<=1 ? 1 : tasks+1;
  }

// Every element and every task index exactly once; parallelFor stays within the threads its grain allows.
void dispatch(size_t grain, bool serial) {
  const auto caller = std::this_thread::get_id();
  for(const size_t n:sizes) {
    std::vector<uint32_t> items(n);
    std::iota(items.begin(),items.end(),0u);
    std::vector<std::atomic<uint32_t>> seen(n);
    std::vector<std::thread::id> who(n);
    Workers::parallelFor(items,[&](uint32_t& item) {
      seen[item].fetch_add(1,std::memory_order_relaxed);
      who[item] = std::this_thread::get_id();
      // Some work, so the pool's threads find elements left when they wake.
      volatile uint32_t spin = 0;
      for(uint32_t i=0; i<2000; ++i)
        spin = spin+i;
      });
    for(size_t i=0; i<n; ++i)
      require(seen[i].load()==1,"parallelFor of "+std::to_string(n)+" handled element "+std::to_string(i)+" "+
                                std::to_string(seen[i].load())+" times");
    if(!serial && n>128) {
      // The tasks the dispatch woke, against the grain this case set: an execWork that ignored the grain fails here.
      const size_t tasks = std::max<size_t>(1,std::min<size_t>((n+grain-1)/grain-1,Workers::maxThreads()));
      require(Workers::lastPoolTasks()==tasks,"parallelFor of "+std::to_string(n)+" at grain "+std::to_string(grain)+
                                             " asked "+std::to_string(Workers::lastPoolTasks())+" pool tasks, not "+
                                             std::to_string(tasks));
      }
    const std::set<std::thread::id> threads(who.begin(),who.end());
    const size_t bound = serial ? 1 : threadBound(n,grain);
    require(threads.size()<=bound,"parallelFor of "+std::to_string(n)+" at grain "+std::to_string(grain)+" ran on "+
                                  std::to_string(threads.size())+" threads, more than "+std::to_string(bound));
    if(bound==1 && n>0)
      require(*threads.begin()==caller,"parallelFor of "+std::to_string(n)+" left the calling thread");

    std::vector<std::atomic<uint32_t>> tasks(n);
    Workers::parallelTasks(n,[&](size_t index) {
      tasks[index].fetch_add(1,std::memory_order_relaxed);
      });
    for(size_t i=0; i<n; ++i)
      require(tasks[i].load()==1,"parallelTasks("+std::to_string(n)+") ran index "+std::to_string(i)+" "+
                                 std::to_string(tasks[i].load())+" times");
    std::printf("  grain %zu, %zu elements: %zu threads (bound %zu)\n",grain,n,threads.size(),bound);
    }

  // Stress rapid back-to-back lock-free epochs, caller participation in parallelTasks, and large captures.
  uint64_t pad0 = 11, pad1 = 22, pad2 = 33, pad3 = 44, pad4 = 55, pad5 = 66, pad6 = 77, pad7 = 88;
  for(uint32_t round=0; round<64; ++round) {
    const size_t tcount = (round%5==0) ? 1 : (round%5==1 ? 2 : (round%5==2 ? 8 : 64));
    std::vector<std::atomic<uint32_t>> hit(tcount);
    std::atomic<uint64_t> checksum{0};
    Workers::parallelTasks(tcount,[&,pad0,pad1,pad2,pad3,pad4,pad5,pad6,pad7](size_t idx) {
      hit[idx].fetch_add(1,std::memory_order_relaxed);
      checksum.fetch_add(uint64_t(idx)+pad0+pad1+pad2+pad3+pad4+pad5+pad6+pad7,std::memory_order_relaxed);
      });
    for(size_t i=0; i<tcount; ++i)
      require(hit[i].load()==1,"stress parallelTasks round "+std::to_string(round)+" idx "+std::to_string(i));
    const uint64_t expectedSum = (uint64_t(tcount)*uint64_t(tcount-1))/2 +
                                 uint64_t(tcount)*(pad0+pad1+pad2+pad3+pad4+pad5+pad6+pad7);
    require(checksum.load()==expectedSum,"stress parallelTasks checksum mismatch");
    }

  // Explicit grainOverride (< 128 elements) must wake workers when JIVAT_WORKERS_GRAIN is unset.
  if(!serial && std::getenv("JIVAT_WORKERS_GRAIN")==nullptr && Workers::maxThreads()>=2) {
    std::vector<uint32_t> small(64);
    std::iota(small.begin(),small.end(),0u);
    std::vector<std::atomic<uint32_t>> seenSmall(small.size());
    Workers::parallelFor(small,[&](uint32_t& item) {
      seenSmall[item].fetch_add(1,std::memory_order_relaxed);
      },24,4);
    for(size_t i=0; i<small.size(); ++i)
      require(seenSmall[i].load()==1,"explicit grainOverride handled every item once");
    require(Workers::lastPoolTasks()>=2,"explicit grainOverride(24) on 64 elements wakes pool tasks");
    }

  // Concurrent external dispatchers must serialize cleanly via dispatchSync without data races.
  if(!serial) {
    std::atomic<uint64_t> total{0};
    auto runner = [&](uint64_t base) {
      std::vector<uint64_t> data(200);
      std::iota(data.begin(),data.end(),base);
      for(int r=0; r<8; ++r) {
        Workers::parallelFor(data,[&](uint64_t& v) {
          total.fetch_add(v,std::memory_order_relaxed);
          },24,4);
        }
      };
    std::thread t1(runner,1);
    std::thread t2(runner,1000);
    t1.join();
    t2.join();
    const uint64_t sum1 = 8ull * (200ull * (1ull + 200ull) / 2ull);
    const uint64_t sum2 = 8ull * (200ull * (1000ull + 1199ull) / 2ull);
    require(total.load()==sum1+sum2,"concurrent Workers::parallelFor callers produced exact sum");
    }
  }

int child(const char* grain, size_t expected, bool serial) {
  try {
    if(grain!=nullptr)
      setenv("JIVAT_WORKERS_GRAIN",grain,1); else
      unsetenv("JIVAT_WORKERS_GRAIN");
    if(serial)
      Workers::setSerialExecution(true);
    dispatch(expected,serial);
    if(serial)
      require(!Workers::workerPoolCreated(),"the serial mode created the worker pool");
    else
      require(Workers::taskGrain()==expected,std::string("JIVAT_WORKERS_GRAIN=")+(grain ? grain : "(unset)")+
                                             " gives grain "+std::to_string(Workers::taskGrain())+", not "+
                                             std::to_string(expected));
    std::fflush(stdout);
    return 0;
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"workers: %s\n",e.what());
    return 1;
    }
  }
}

// The rule itself, on a 32-thread machine (maxThreads 16) and on one core.
void poolRule() {
  struct Row final { size_t n, grain; uint32_t cap, tasks; };
  const Row rows[] = {
    {129,128,16,1}, {256,128,16,1}, {257,128,16,2}, {1053,128,16,8}, {5000,128,16,16},
    {129,64,16,2},  {1053,64,16,16}, {1053,64,10,10}, {1053,16,16,16}, {129,16,16,8}, {1053,64,1,1},
    };
  for(const auto& r:rows)
    require(Workers::poolTasks(r.n,r.grain,r.cap)==r.tasks,"poolTasks("+std::to_string(r.n)+","+std::to_string(r.grain)+","+
                                                          std::to_string(r.cap)+") is "+
                                                          std::to_string(Workers::poolTasks(r.n,r.grain,r.cap))+", not "+
                                                          std::to_string(r.tasks));
  }

int main() {
  try {
    poolRule();
    }
  catch(const std::exception& e) {
    std::fprintf(stderr,"workers: %s\n",e.what());
    return 1;
    }
  struct Case final { const char* grain; size_t expected; bool serial; };
  const Case cases[] = {
    {"128",128,false}, {"64",64,false}, {"16",16,false},
    // the default, and values outside 16..1024 fall back to it with a line in the log
    {nullptr,64,false}, {"15",64,false}, {"1025",64,false}, {"abc",64,false}, {"64x",64,false},
    {nullptr,64,true},
    };
  int failed = 0;
  for(const auto& c:cases) {
    std::printf("== %s, JIVAT_WORKERS_GRAIN=%s\n",c.serial ? "serial" : "pool",c.grain ? c.grain : "(unset)");
    std::fflush(stdout);
    const auto pid = fork();
    if(pid==0)
      _exit(child(c.grain,c.expected,c.serial));
    int status = 0;
    if(pid<0 || waitpid(pid,&status,0)!=pid || !WIFEXITED(status) || WEXITSTATUS(status)!=0) {
      std::fprintf(stderr,"workers: case failed\n");
      ++failed;
      }
    }
  if(failed>0) {
    std::fprintf(stderr,"workers: %d of %zu cases failed\n",failed,sizeof(cases)/sizeof(cases[0]));
    return 1;
    }
  std::printf("workers: %zu cases passed\n",sizeof(cases)/sizeof(cases[0]));
  return 0;
  }
