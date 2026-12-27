#include "frameprofile.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
void require(bool condition, const char* message) {
  if(!condition)
    throw std::runtime_error(message);
  }

std::vector<std::string_view> columns(std::string_view line) {
  std::vector<std::string_view> result;
  size_t begin=0;
  for(size_t end=0;end<=line.size();++end)
    if(end==line.size() || line[end]==',') {
      result.push_back(line.substr(begin,end-begin));
      begin=end+1;
      }
  return result;
  }

void check(size_t attempts, size_t expectedRows, size_t overflow) {
  char directory[]="/tmp/gothic-frame-profile-XXXXXX";
  require(mkdtemp(directory)!=nullptr,"cannot create temporary directory");
  const auto path=std::filesystem::path(directory)/"frames.csv";
  try {
    require(setenv("OPENGOTHIC_FRAME_PROFILE",path.c_str(),1)==0,"cannot set profile path");
    require(FrameProfile::enabled(),"profiler must be enabled before allocating a chunk");
    FrameProfile::gpuQueues(36,64);
    void* first=nullptr;
    void* geometry=nullptr;
    void* passes=nullptr;
    void* compute=nullptr;
    void* async=nullptr;
    void* worker=nullptr;
    void* previous=nullptr;
    for(size_t i=0;i<attempts;++i) {
      FrameProfile::Attempt attempt(uint8_t(i%3));
      FrameProfile::sample("segment-"+std::to_string(i/4096),i);
      FrameProfile::Scope scope(FrameProfile::Zone::Tick);
      scope.add(FrameProfile::Amount::DrawCalls,i);
      FrameProfile::add(FrameProfile::Amount::MeshLevel4,i+1);
      FrameProfile::add(FrameProfile::Amount::PhysicsDemandOutside,i+2);
      attempt.outcome(FrameProfile::Outcome::Submitted);
      if(i==1) {
        // Submit the previous frame on its adopted recording context.
        FrameProfile::adoptContext(previous);
        auto* delayed=FrameProfile::gpuSubmitted();
        auto* delayedPasses=FrameProfile::gpuPassesSubmitted();
        require(delayed==first && delayed==delayedPasses,"GPU span and passes split across attempts");
        FrameProfile::gpuPassesCompleted(delayedPasses,{});
        FrameProfile::gpuCompletedNs(delayed,11,true);
        FrameProfile::dropContext();
        }
      auto* record=FrameProfile::gpuSubmitted();
      require((record!=nullptr)==(i<expectedRows),"attempt capacity mismatch");
      if(i==0) {
        previous=FrameProfile::captureContext();
        first=record;
        geometry=FrameProfile::geometrySubmitted();
        passes=FrameProfile::gpuPassesSubmitted();
        compute=FrameProfile::gpuPassesSubmitted();
        async=passes;
        FrameProfile::asyncSubmitted(record,async);
        FrameProfile::asyncSubmitted(record);
        }
      else {
        if(i==1 || i==2)
          FrameProfile::asyncSubmitted(record);
        if(i==2)
          FrameProfile::asyncCompletedNs(record,0,false); // the queue has no timestamps
        FrameProfile::gpuCompletedNs(record,100+i,true);
        if(i==1)
          worker=FrameProfile::captureContext();
        if(i==2)
          FrameProfile::gpuPassesCompleted(FrameProfile::gpuPassesSubmitted(),{{"compute","early",42,0,0,0,1,true,true,15}});
        if(i==8192) {
          FrameProfile::adoptContext(worker);
          FrameProfile::add(FrameProfile::Amount::DrawCalls,7);
          FrameProfile::dropContext();
          }
        }
      }
    // Complete the first chunk's work only after all subsequent chunks exist.
    FrameProfile::asyncCompletedNs(first,40,true);
    FrameProfile::asyncCompletedNs(first,2,true);
    FrameProfile::gpuCompletedNs(first,123456789,true);
    FrameProfile::geometryCompleted(geometry,42,true);
    FrameProfile::gpuPassesCompleted(passes,{{"render","first chunk",987,0,0,1,0,true}});
    FrameProfile::gpuPassesCompleted(compute,{{"compute","first chunk",12,3,4,0,2,true}});
    FrameProfile::gpuPassesCompleted(async,{{"compute","GI",40,0,0,0,1,true,true,500},{"compute","SSAO",0,0,0,0,1,false,true}});
    FrameProfile::flush();
    require(!FrameProfile::enabled(),"profiler must be closed after flush");
    // Shutdown callbacks must retain valid records even after output is closed.
    FrameProfile::gpuCompletedNs(first,1,true);
    FrameProfile::geometryCompleted(geometry,1,true);
    FrameProfile::gpuPassesCompleted(passes,{{"render","after flush",1,0,0,1,0,true}});

    std::ifstream csv(path);
    std::string header;
    require(bool(std::getline(csv,header)),"missing CSV header");
    const auto names=columns(header);
    const auto column=[&](std::string_view name) {
      const auto found=std::find(names.begin(),names.end(),name);
      require(found!=names.end(),"missing CSV column");
      return size_t(found-names.begin());
      };
    const auto gpu=column("gpu_ns"), done=column("gpu_done"), tick=column("tick_calls");
    const auto tickNs=column("tick_ns"), firstTick=column("tick_first_ns"), lastTick=column("tick_last_ns");
    const auto firstUi=column("ui_first_ns"), lastUi=column("ui_last_ns");
    const auto draws=column("draw_calls"), triangles=column("triangles"), geometryDone=column("geometry_done");
    const auto meshLevel4=column("mesh_level4");
    const auto outside=column("physics_demand_outside");
    const auto asyncNs=column("async_ns"), asyncDone=column("async_done"), asyncBuffers=column("async_buffers");
    const auto gpuBits=column("gpu_timestamp_bits"), asyncBits=column("async_timestamp_bits");
    size_t rows=0;
    for(std::string line;std::getline(csv,line);++rows) {
      const auto cells=columns(line);
      require(cells.size()==names.size(),"wrong CSV column count");
      const auto number=[&](size_t index) { return std::stoull(std::string(cells[index])); };
      require(number(0)==rows && number(1)==rows%3 && number(4)==rows,"nonsequential attempt/frame");
      require(cells[3]=="segment-"+std::to_string(rows/4096),"wrong segment across chunk boundary");
      require(number(8)==unsigned(FrameProfile::Outcome::Submitted),"wrong attempt outcome");
      require(number(10)==overflow,"wrong overflow count");
      require(number(tick)==1 && number(draws)==rows+(rows==1 ? 7u : 0u),"scope recorded in wrong attempt");
      require(number(5)<=number(firstTick) && number(lastTick)<=number(7) &&
              number(lastTick)-number(firstTick)==number(tickNs),"incorrect absolute scope times");
      require(number(firstUi)==0 && number(lastUi)==0,"unused scope has timestamps");
      require(number(meshLevel4)==rows+1,"mesh level 4 count recorded in wrong attempt or column");
      require(number(outside)==rows+2,"physics demand recorded in wrong attempt or column");
      require(number(done)==1 && number(gpu)==(rows==0 ? 123456800 : 100+rows),"GPU callback recorded in wrong attempt");
      require(number(triangles)==(rows==0 ? 42u : 0u) && number(geometryDone)==(rows==0 ? 1u : 0u),
              "geometry callback recorded in wrong attempt");
      // One attempt with two finished async buffers, one still running, one without timestamps, the rest without any.
      require(number(asyncBuffers)==(rows==0 ? 2u : rows<3 ? 1u : 0u) && number(asyncDone)==(rows==0 ? 1u : 0u) &&
              number(asyncNs)==(rows==0 ? 42u : 0u),"async queue recorded in wrong attempt");
      require(number(gpuBits)==36 && number(asyncBits)==64,"wrong timestamp bits");
      }
    require(rows==expectedRows,"wrong CSV row count");
    std::ifstream sidecar(path.string()+".gpu.csv");
    std::string line;
    require(bool(std::getline(sidecar,line)),"missing GPU sidecar header");
    require(bool(std::getline(sidecar,line)) && line.find("0,0,segment-0,0,0,render,\"first chunk\",987,")==0,
            "GPU passes recorded in wrong attempt");
    require(bool(std::getline(sidecar,line)) && line=="0,0,segment-0,0,1,compute,\"first chunk\",12,3,4,0,2,1,graphics,",
            "reused label changed the pass type, order or counters");
    require(bool(std::getline(sidecar,line)) && line=="0,0,segment-0,0,2,compute,\"GI\",40,0,0,0,1,1,async,500","wrong async pass");
    require(bool(std::getline(sidecar,line)) && line=="0,0,segment-0,0,3,compute,\"SSAO\",0,0,0,0,1,0,async,",
            "wrong async pass without timestamps");
    require(bool(std::getline(sidecar,line)) && line=="2,2,segment-0,2,0,compute,\"early\",42,0,0,0,1,1,async,15",
            "spooled GPU pass missing or out of order");
    require(!std::getline(sidecar,line),"unexpected GPU pass row");
    std::cout << "frame profile: " << rows << " rows, overflow=" << overflow << ", callbacks preserved\n";
    }
  catch(...) {
    std::filesystem::remove_all(directory);
    throw;
    }
  std::filesystem::remove_all(directory);
  }
}

int main() {
  // Each process sets its path before the first access to the process-lifetime recorder.
  for(const auto attempts:{size_t(25000),size_t(262145)}) {
    const auto child=fork();
    if(child==0) {
      try {
        check(attempts,std::min(attempts,size_t(262144)),attempts>262144 ? 1 : 0);
        std::cout.flush();
        _exit(0);
        }
      catch(const std::exception& error) {
        std::cerr << "frame profile: " << error.what() << '\n';
        _exit(1);
        }
      }
    int status=0;
    if(child<0 || waitpid(child,&status,0)!=child || !WIFEXITED(status) || WEXITSTATUS(status)!=0)
      return 1;
    }
  return 0;
  }
