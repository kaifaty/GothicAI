#include "commandline.h"
#include "gamemusic.h"
#include "gothic.h"
#include "resources.h"
#include "utils/workers.h"

#include "game/bodyobservations.h"
#include "game/gamehost.h"
#include "game/gamesession.h"
#include "game/playercontrol.h"
#include "game/simulationstep.h"
#include "testbench.h"
#include "testbench_internal.h"
#include "world/benchhooks.h"
#include "world/objects/npc.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using testbench_detail::bench;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

void require(bool ok, const char* message) {
  if(!ok)
    throw std::runtime_error(message);
  }

struct RefusingHost final : GameHost {
  unsigned remaining = 0;

  bool tick(uint64_t) override {
    if(remaining==0)
      return true;
    --remaining;
    return false;
    }
  };

void resetClock() {
  bench.started = true;
  bench.done = false;
  bench.world.deterministic = false;
  bench.step = 0;
  bench.frameMs = 0;
  bench.pendingFrame.reset();
  bench.slow = 1.f;
  bench.slowAcc = 0;
  bench.gameFrames.clear();
  }

enum class Clock { Grid, Fixed, Explicit, Slow };

void checkSequence(RefusingHost& host, Clock mode, unsigned refusals, size_t stallAt) {
  resetClock();
  const std::vector<uint64_t> grid = {33,33,34,33,33,34};
  auto expected = grid;
  if(mode==Clock::Explicit) {
    bench.gameFrames = {10,50,17,33,25};
    expected = {10,50,17,33,25,34};
    }
  if(mode==Clock::Fixed)
    expected.assign(grid.size(),25);
  if(mode==Clock::Slow) {
    bench.slow = 2.f;
    bench.slowAcc = 750;
    expected = {17,16,17,17,16,17};
    }

  for(size_t i=0;i<expected.size();++i) {
    host.remaining = i==stallAt ? refusals : 0;
    const auto queue = bench.gameFrames;
    const auto remainder = bench.slowAcc;
    const auto previous = BodyObservations::currentStep();
    const auto attempts = host.remaining+1;
    for(unsigned n=1;n<=attempts;++n) {
      const auto dt = mode==Clock::Fixed ? TestBench::frameDt(25,true) : Bench::frameDt(7);
      require(dt==expected[i] && bench.step==i+1, "attempt changed step or dt");
      const bool accepted = SimulationStep::worldStep(dt);
      require(accepted==(n==attempts), "unexpected world step result");
      require(BodyObservations::currentStep()==previous+uint64_t(accepted), "wrong observation step");
      if(!accepted) {
        require(bench.slowAcc==remainder && bench.gameFrames==queue, "refusal spent clock state");
        require(bench.pendingFrame && bench.pendingFrame->started, "refusal lost the prepared frame");
        }
      }
    require(!bench.pendingFrame, "accepted frame still pending");
    if(!queue.empty())
      require(bench.gameFrames.size()+1==queue.size(), "wrong number of explicit frames spent");
    }
  require(bench.gameFrames.empty(), "unconsumed explicit frames");
  if(mode==Clock::Slow)
    require(bench.slowAcc==750, "lost fractional slow time");
  }

void checkManualStep(RefusingHost& host, bool deterministic) {
  resetClock();
  bench.world.deterministic = deterministic;
  bench.gameFrames = {50,17};
  SimulationStep::FramePacing pacing;
  pacing.togglePause();
  host.remaining = 1;
  for(bool accepted : {false,true}) {
    require(pacing.suspended(), "manual step did not pause");
    pacing.requestSingleStep();
    require(!pacing.suspended(), "manual step not armed");
    const auto dt = pacing.prepare(7);
    require(dt==50 && bench.step==1, "manual step replaced the pending frame");
    require(SimulationStep::worldStep(dt)==accepted, "wrong manual step result");
    require(bench.gameFrames.front()==(accepted ? 17u : 50u), "manual step spent wrong frame");
    }
  require(pacing.suspended() && bench.gameFrames.size()==1, "single step failed to suspend");
  }

void checkClock() {
  RefusingHost host;
  for(unsigned refusals : {0u,4u,5u})
    for(size_t stall : {0u,3u})
      for(auto mode : {Clock::Grid,Clock::Fixed,Clock::Explicit,Clock::Slow})
        checkSequence(host,mode,refusals,stall);

  checkManualStep(host,false);
  checkManualStep(host,true);
  for(bool done : {false,true}) {
    resetClock();
    bench.started = done;
    bench.done = done;
    bench.gameFrames = {50};
    SimulationStep::FramePacing pacing;
    require(pacing.prepare(7)==7, "inactive bench changed frame time");
    pacing.togglePause();
    pacing.requestSingleStep();
    require(pacing.prepare(7)==16, "ordinary manual step changed");
    require(bench.step==0 && bench.gameFrames.size()==1, "inactive bench spent a frame");
    }
  }

// Only the optional -g integration run needs a local game installation.
struct Scenario {
  fs::path root;

  Scenario() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    for(unsigned i=0;i<100;++i) {
      root = fs::temp_directory_path()/("combat-clock-"+std::to_string(stamp)+"-"+std::to_string(i));
      if(fs::create_directory(root))
        return;
      }
    throw std::runtime_error("cannot reserve temporary scenario directory");
    }

  ~Scenario() {
    TestBench::retarget({});
    std::error_code ec;
    fs::remove_all(root,ec);
    }
  };

void checkLoading(Gothic& gothic) {
  Scenario files;
  const auto script = files.root/"loading.bench";
  std::ofstream(script) << "deterministic on\nstreaming wait\nstop\n";
  resetClock();
  bench.gameFrames = {10};
  TestBench::frameDt(33);
  TestBench::configure(script.string(),files.root.string());
  require(!bench.pendingFrame && bench.step==0 && bench.gameFrames.empty(), "scenario inherited a pending frame");

  PlayerControl player;
  bool joined = false;
  auto hold = [&] {
    return SimulationStep::holdHeadlessFrame(player,[&] {
      require(gothic.finishLoading() && gothic.player() && gothic.world(), "world load failed");
      joined = true;
      });
    };
  // Park the loader before creating the world so the Loading check cannot race Finalize.
  std::promise<void> release;
  gothic.startLoad("",[&gothic,gate=release.get_future().share()](std::unique_ptr<GameSession>&&) {
    gate.wait();
    return gothic.createRpgSession(std::string(gothic.defaultWorld()));
    });
  const bool held = hold();
  release.set_value();
  require(held && !joined && bench.step==0 && !bench.pendingFrame, "loading spent a step");
  const auto deadline = std::chrono::steady_clock::now()+60s;
  while(!joined) {
    require(std::chrono::steady_clock::now()<deadline, "loader timeout");
    require(hold(), "world advanced before finalize");
    }
  require(bench.started && bench.step==0 && !bench.pendingFrame, "finalize spent a frame");

  auto step = [&]() {
    const auto dt = Bench::frameDt(33);
    if(!SimulationStep::worldPlayerStep(dt,player))
      return uint64_t(0);
    SimulationStep::finishStep(dt,player);
    return dt;
    };
  while(!TestBench::simulationFrozen()) {
    require(!TestBench::done() && bench.step<100 && std::chrono::steady_clock::now()<deadline,
            "streaming wait never started");
    require(!hold(), "unexpected hold before streaming wait");
    step();
    }

  bench.slow = 2.f;
  bench.slowAcc = 750;
  bench.gameFrames = {50,17};
  const auto tick = gothic.world()->tickCount();
  const auto number = bench.step;
  for(int i=0;i<4;++i) {
    require(hold(), "streaming wait ended early");
    require(gothic.world()->tickCount()==tick && bench.step==number && !bench.pendingFrame,
            "frozen frame advanced the world or clock");
    require(bench.slowAcc==750 && bench.gameFrames.size()==2, "frozen frame spent clock state");
    }
  require(!hold(), "streaming wait did not release");
  TestBench::flushOutput();
  std::ifstream events(files.root/"events.jsonl");
  std::string line;
  while(std::getline(events,line) && line.find("\"kind\":\"streaming_ready\"")==std::string::npos) {}
  require(bool(events), "missing streaming_ready");

  uint64_t dt = 0;
  while(dt==0 && std::chrono::steady_clock::now()<deadline)
    dt = step();
  require(dt==50 && bench.step==number+1 && gothic.world()->tickCount()>tick, "wrong step after wait");
  require(bench.slowAcc==750 && bench.gameFrames.size()==1 && bench.gameFrames.front()==17,
          "resume spent wrong clock state");
  }
}

int main(int argc, const char** argv) {
  try {
    require(!testbench_detail::scenarioPath, "unset JIVAT_BENCH for the clock contract");
    TestBench::install();
    checkClock();
    if(argc>1) {
      Workers::setSerialExecution(true);
      CommandLine commandLine(argc,argv);
      Resources resources;
      Gothic gothic;
      gothic.isNpcInDialogFn = [](const Npc*) { return false; };
      gothic.setupGlobalScripts();
      GameMusic music;
      try {
        checkLoading(gothic);
      } catch(...) {
        gothic.cancelLoading();
        gothic.clearGame().reset();
        throw;
        }
      gothic.clearGame().reset();
      }
    std::printf("{\"test\":\"combat_clock\",\"passed\":true,\"world\":%s}\n",argc>1 ? "true" : "false");
    return 0;
  } catch(const std::exception& error) {
    std::fprintf(stderr,"combat-clock-test: %s\n",error.what());
    return 1;
    }
  }
