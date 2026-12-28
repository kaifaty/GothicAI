// Two headless processes on the real island. The socket pairs carry only
// invitations, clock barriers and the final test result. Gameplay uses UDP.
#include "network_impairment.h"
#include "replication.h"
#include "island_network_view.h"
#include "islandhero.h"
#include "islandservices.h"
#include "islandworld.h"
#include "physics/dynamicworld.h"
#include "resources.h"

#include <sys/wait.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <thread>

using namespace Jivat::Network;
using Tempest::Vec3;

namespace {
constexpr Compatibility Build{42,{1,2,3}};
constexpr int Steps = 360;
constexpr int ResetAt = 210;
constexpr int StopAt = 300;
constexpr int Start[] = {0,60};

void require(bool ok,const char* why) {
  if(!ok)
    throw std::runtime_error(why);
  }

template<class T>
void writeTest(int fd,const T& value) {
  require(send(fd,&value,sizeof(value),0)==ssize_t(sizeof(value)),"Test coordination write failed");
  }

template<class T>
T readTest(int fd) {
  T value{};
  require(recv(fd,&value,sizeof(value),MSG_WAITALL)==ssize_t(sizeof(value)),"Test coordination read failed");
  return value;
  }

struct Result {
  Jivat::Network::Pose last{};
  int joined = -1;
  int recovered = -1;
  int updates = 0;
  };

Result follow(int fd,int index) {
  const auto invitation = readTest<Invitation>(fd);
  Runtime runtime;
  Guest guest(invitation,Build);
  Replica view;
  Result result;
  const char* shots = std::getenv("ISLAND_SHOTS_DIR");
  std::unique_ptr<IslandNetworkView> display;
  Jivat::Network::Pose first{};
  for(int frame=Start[index];frame<Steps;++frame) {
    require(readTest<int>(fd)==frame,"Clock barrier mismatch");
    const auto admission = guest.tick(double(frame)/60);
    require(admission==Admission::Pending || admission==Admission::Accepted,"Guest connection failed");
    if(admission==Admission::Accepted) {
      Packet packet;
      while(guest.receive(packet)) {
        if(!view.apply(packet))
          continue;
        if(result.joined<0) {
          const auto initial = view.poses();
          require(initial.size()==size_t(index+1) && initial[0].id.raw==1 &&
                  (index==0 || initial[1].id.raw==2),"Wrong initial visible set");
          result.joined = frame-Start[index];
          }
        for(auto& pose:view.poses()) {
          if(pose.id.raw!=uint64_t(2-index))
            continue;
          if(!first.id)
            first = pose;
          if(frame>ResetAt && result.recovered<0)
            result.recovered = frame-ResetAt;
          if(pose.x!=result.last.x || pose.z!=result.last.z)
            ++result.updates;
          result.last = pose;
          }
        }
      if(frame==ResetAt) {
        require(view.acknowledgement()!=0,"No baseline to invalidate");
        view.reset();
        }
      // Fixed test input and acknowledgement. Identity is implicit in the slot.
      Packet input;
      input.size = 7;
      for(unsigned j=0;j<4;++j)
        input.bytes[j] = uint8_t(view.acknowledgement()>>(8*j));
      const bool pause = index==0 ? (frame>=120 && frame<174) : (frame>=195 && frame<249);
      input.bytes[4] = frame<StopAt && !pause ? 1 : 0;
      input.bytes[5] = uint8_t(frame);
      input.bytes[6] = uint8_t(frame>>8);
      require(guest.send(input) && guest.queuedBytes()==input.size,"Guest input queue");
      }
    if(shots && *shots && frame>=90 && frame%3==0) {
      if(!display)
        display = std::make_unique<IslandNetworkView>(index,shots);
      display->draw(view.poses(),frame);
      }
    writeTest(fd,frame);
    }
  require(result.joined>=0 && result.recovered>0 && result.updates>30,"Missing remote movement or recovery");
  require(std::hypot(result.last.x-first.x,result.last.z-first.z)>150,"Remote hero did not travel");
  return result;
  }

struct Child {
  int fd = -1;
  pid_t pid = -1;

  void launch(int index) {
    int pair[2];
    require(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0,"Cannot create test channel");
    pid = fork();
    require(pid>=0,"Cannot launch guest");
    if(pid==0) {
      close(pair[0]);
      try {
        writeTest(pair[1],follow(pair[1],index));
        _exit(0);
        }
      catch(const std::exception& e) {
        std::fprintf(stderr,"Guest %d failed: %s\n",index,e.what());
        _exit(1);
        }
      }
    close(pair[1]);
    fd = pair[0];
    }

  ~Child() {
    if(fd>=0)
      close(fd);
    if(pid>0)
      waitpid(pid,nullptr,0);
    }
  };

Jivat::Network::Pose poseOf(modkit::EntityId id,const island::Hero& hero) {
  const Vec3 p = hero.position();
  return {id,int32_t(std::lround(p.x)),int32_t(std::lround(p.y)),int32_t(std::lround(p.z)),
          int32_t(std::lround(hero.yaw()))};
  }

void run() {
  Child child[2];
  child[0].launch(0);
  child[1].launch(1);
  const island::DataDir data{ISLAND_DATA_DIR};
  island::useIslandFolders(data);
  island::Arguments args(data.root);
  Resources resources;
  island::Options options(data.root);
  island::Services services;
  island::World world(data);
  require(Resources::selectedBaseFingerprint().empty(),"Unexpected RPG base");
  services.physics = &world.physics();
  const auto& start = world.start();
  const float angle = start.yaw*3.14159265f/180.f;
  const float x = start.feet.x-190.f*std::sin(angle);
  const float z = start.feet.z+190.f*std::cos(angle);
  island::Hero heroes[] = {{world.physics(),start.feet+Vec3(0,5,0),start.yaw},
                           {world.physics(),Vec3(x,world.land(x,z)+5,z),start.yaw}};
  modkit::IdGenerator ids;
  const modkit::EntityId id[] = {ids.allocEntity(),ids.allocEntity()};

  Runtime runtime;
  Host host("127.0.0.1",2,Build);
  NetworkImpairment relay[] = {NetworkImpairment(host.port()),NetworkImpairment(host.port())};
  for(int i=0;i<200 && !host.ready();++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  Publisher publisher[2];
  PlayerCommand commands[2]{};
  uint16_t peak[2]{};
  int lastInput[2] = {-1,-1};
  enum Phase { Waiting, HasBase, RequestedFull, Recovered };
  Phase phase[2]{};
  Jivat::Network::Pose poses[2]{};
  for(int frame=0;frame<Steps;++frame) {
    for(int i=0;i<2;++i) {
      if(frame<Start[i])
        continue;
      if(frame==Start[i])
        writeTest(child[i].fd,host.invite(uint32_t(10+i),"127.0.0.1:"+std::to_string(relay[i].port())));
      relay[i].step();
      writeTest(child[i].fd,frame);
      require(readTest<int>(child[i].fd)==frame,"Guest tick failed");
      }
    host.tick(double(frame)/60);
    bool active[2]{};
    for(int slot=0;slot<2;++slot) {
      if(!host.participant(slot))
        continue;
      const int i = int(host.participant(slot))-10;
      require(i==0 || i==1,"Unknown participant");
      active[i] = true;
      Packet p;
      while(host.receive(slot,p)) {
        require(p.size==7 && p.bytes[4]<=1,"Invalid input");
        const int sent = p.bytes[5]+256*p.bytes[6];
        if(sent<=lastInput[i])
          continue;
        lastInput[i] = sent;
        uint32_t ack = 0;
        for(unsigned j=0;j<4;++j)
          ack |= uint32_t(p.bytes[j])<<(8*j);
        if(sent<ResetAt && ack!=0)
          phase[i] = HasBase;
        if(sent>=ResetAt && ack==0 && phase[i]==HasBase)
          phase[i] = RequestedFull;
        if(ack!=0 && phase[i]==RequestedFull)
          phase[i] = Recovered;
        publisher[i].acknowledge(ack);
        commands[i].forward = float(p.bytes[4]);
        }
      }
    const auto dt = uint64_t((frame+1)*1000/60-frame*1000/60);
    for(int i=0;i<2;++i)
      heroes[i].tick(commands[i],dt);
    world.physics().tick(dt);
    Jivat::Network::Pose visible[2]{};
    size_t count = 0;
    for(int i=0;i<2;++i) {
      poses[i] = poseOf(id[i],heroes[i]);
      if(active[i])
        visible[count++] = poses[i];
      }
    for(int slot=0;slot<2;++slot) {
      if(!host.participant(slot))
        continue;
      const int i = int(host.participant(slot))-10;
      auto packet = publisher[i].snapshot({visible,count},poses[i],5000);
      require(host.send(slot,packet),"Snapshot queue rejected pose");
      peak[i] = std::max(peak[i],host.queuedBytes(slot));
      }
    }
  for(int i=0;i<2;++i) {
    const auto result = readTest<Result>(child[i].fd);
    auto& link = relay[i];
    require(phase[i]==Recovered,"Host never observed the resynchronization round trip");
    require(result.last==poses[1-i],"Remote pose did not converge");
    require(link.lost && link.duplicated && link.reordered,"Missing UDP impairment");
    std::printf("guest=%d join_ticks=%d recovery_ticks=%d updates=%d queued_bytes=%u "
                "down_bytes=%llu up_bytes=%llu lost=%u reordered=%u duplicated=%u\n",
                i,result.joined,result.recovered,result.updates,unsigned(peak[i]),
                static_cast<unsigned long long>(link.serverBytes),static_cast<unsigned long long>(link.clientBytes),
                link.lost,link.reordered,link.duplicated);
    }
  }
}

int main() try {
  alarm(std::getenv("ISLAND_SHOTS_DIR") ? 480 : 90);
  run();
  return 0;
  }
catch(const std::exception& e) {
  std::fprintf(stderr,"Island network failed: %s\n",e.what());
  return 1;
  }
