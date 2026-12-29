// Two guests on the real island. The socket pairs carry only
// invitations, clock barriers and the final test result. Gameplay uses UDP.
#include "network_impairment.h"
#include "interpolation.h"
#include "prediction.h"
#include "replication.h"
#include "island_network_view.h"
#include "islandhero.h"
#include "islandservices.h"
#include "islandworld.h"
#include "physics/dynamicworld.h"
#include "resources.h"
#include "island_owner_snapshot.h"
#include "island_prediction_scenario.h"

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
constexpr int WarpAt = 255;
constexpr int StopAt = 300;
constexpr int Start[] = {0,60};
static_assert(WarpAt<=255 && Steps-WarpAt<=255); // One-byte input number within each epoch.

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

struct Headless {
  static island::DataDir folders() {
    island::DataDir data{ISLAND_DATA_DIR};
    island::useIslandFolders(data);
    return data;
    }
  island::DataDir data = folders();
  island::Arguments args{data.root};
  Resources resources;
  island::Options options{data.root};
  island::Services services;
  island::World world{data};

  Headless() { services.physics = &world.physics(); }
  };

Jivat::Network::Pose poseOf(modkit::EntityId id,const island::Hero& hero);

struct Result {
  Jivat::Network::Pose local{};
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
  Interpolation remote;
  Prediction prediction;
  uint32_t epoch = 0, sent = 0, confirmed = 0;
  const modkit::EntityId id{uint64_t(index+1)};
  int effects = 0;
  int sampleChanges = 0;
  Jivat::Network::Pose previous{};
  Result result;
  const char* shots = std::getenv("ISLAND_SHOTS_DIR");
  std::unique_ptr<IslandNetworkView> display;
  std::unique_ptr<Headless> headless;
  if(shots && *shots)
    display = std::make_unique<IslandNetworkView>(index,shots);
  else
    headless = std::make_unique<Headless>();
  auto& world = display ? display->simulation() : headless->world;
  island::Hero hero(world.physics(),world.start().feet,world.start().yaw);
  Jivat::Network::Pose first{};
  for(int frame=Start[index];frame<Steps;++frame) {
    require(readTest<int>(fd)==frame,"Clock barrier mismatch");
    const auto admission = guest.tick(double(frame)/60);
    require(admission==Admission::Pending || admission==Admission::Accepted,"Guest connection failed");
    if(admission==Admission::Accepted) {
      Packet packet;
      while(guest.receive(packet)) {
        island_test::Owner owner{};
        require(island_test::extract(packet,owner),"Invalid owner state");
        if(!view.apply(packet))
          continue;
        require(owner.tick<=uint32_t(frame) && owner.epoch>=epoch,"Invalid server clock");
        if(epoch!=owner.epoch) {
          require(owner.ack==0 && prediction.reset(owner.epoch,id,owner.tick,0,hero,owner.state),
                  "Missing authoritative baseline");
          epoch = owner.epoch;
          sent = 0;
          }
        else {
          require(prediction.reconcile(epoch,id,owner.tick,owner.ack,hero,owner.state),
                  "Invalid input confirmation");
          }
        confirmed = owner.ack;
        if(result.joined<0) {
          const auto initial = view.poses();
          require(initial.size()==size_t(index+1) && initial[0].id.raw==1 &&
                  (index==0 || initial[1].id.raw==2),"Wrong initial visible set");
          result.joined = frame-Start[index];
          }
        for(auto& pose:view.poses()) {
          if(pose.id.raw!=uint64_t(2-index))
            continue;
          require(remote.push(2*epoch+uint32_t(frame>ResetAt),owner.tick,pose),"Remote timeline rejected update");
          if(!first.id)
            first = pose;
          if(frame>ResetAt && result.recovered<0)
            result.recovered = frame-ResetAt;
          if(pose.x!=result.last.x || pose.z!=result.last.z)
            ++result.updates;
          result.last = pose;
          }
        }
      // Both headless and rendered guests sample the same presentation clock.
      if(const auto pose=remote.sample(frame-6.); pose && pose->id==result.last.id) {
        if(previous.id && *pose!=previous)
          ++sampleChanges;
        previous = *pose;
        }
      if(frame==ResetAt) {
        require(view.acknowledgement()!=0,"No baseline to invalidate");
        view.reset();
        }
      if(epoch!=0) {
        const int jumpAt = index==0 ? 108 : 165;
        PlayerCommand command;
        command.forward = frame>=StopAt ? 0.f : (frame>=150 && frame<189 ? -1.f : 1.f);
        command.jump = frame==jumpAt;
        const auto dt = uint64_t((frame+1)*1000/60-frame*1000/60);
        require(prediction.record(++sent,command,dt),"Missing prediction history");
        hero.tick(command,dt);
        if(command.jump)
          ++effects; // Only the live input emits an effect.
        result.local = poseOf(id,hero);
        Packet input;
        input.size = 10;
        for(unsigned j=0;j<4;++j)
          input.bytes[j] = uint8_t(view.acknowledgement()>>(8*j));
        input.bytes[4] = uint8_t(command.forward+1);
        input.bytes[5] = uint8_t(frame);
        input.bytes[6] = uint8_t(frame>>8);
        input.bytes[7] = uint8_t(epoch);
        input.bytes[8] = uint8_t(sent);
        // Repeat a single edge until the server can see it despite packet loss.
        input.bytes[9] = uint8_t(frame>=jumpAt && frame<jumpAt+12);
        require(guest.send(input) && guest.queuedBytes()==input.size,"Guest input queue");
        }
      }
    if(display && frame>=90 && frame%3==0) {
      Jivat::Network::Pose rendered[2]{};
      rendered[index] = result.local;
      rendered[1-index] = previous;
      display->draw(rendered,frame);
      }
    writeTest(fd,frame);
    }
  require(effects==1 && hero.state().jumpCount==1 && epoch==2 && confirmed>uint32_t(StopAt-WarpAt),
          "Lost teleport, stop or single jump");
  require(sampleChanges>30 && remote.sample(Steps)==result.last,
          "Missing stop confirmation or final remote sample");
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

// Use the same static collision world for a reference trace and delayed corrections.
void checkPrediction(island::World& world) {
  const auto& start = world.start();
  island::Hero hero(world.physics(),start.feet+Vec3(0,5,0),start.yaw);
  for(int i=0;i<60;++i)
    hero.tick({},17);
  const auto initial = hero.state();
  Packet packet;
  island_test::Owner owner{};
  require(!island_test::extract(packet,owner),"Truncated owner snapshot");
  packet.size = uint16_t(packet.bytes.size());
  require(!island_test::append(packet,{1,0,0,initial}),"Accepted owner snapshot overflow");
  require(initial.grounded,"Prediction start is airborne");
  const modkit::EntityId id{1};
  Prediction stream;
  require(stream.reset(1,id,0,0,hero,initial),"Missing prediction baseline");
  island::Hero::State trace[101]{};
  for(uint32_t i=1;i<=100;++i) {
    PlayerCommand input;
    input.forward = i<25 ? 1.f : (i<42 ? -1.f : 0.f);
    input.jump = i==21;
    const auto dt = i*1000/60-(i-1)*1000/60;
    require(stream.record(i,input,dt),"Lost contiguous input");
    hero.tick(input,dt);
    trace[i] = hero.state();
    if(i==32 || i==48 || i==80 || i==100) {
      const auto ack = i-16;
      const auto expected = poseOf(id,hero);
      hero.teleport(start.feet,0);
      require(stream.reconcile(1,id,i,ack,hero,trace[ack]),"Correction rejected");
      const auto actual = hero.state();
      require(poseOf(id,hero)==expected && actual.inJump==trace[i].inJump &&
              actual.jumpCount==trace[i].jumpCount && actual.landCount==trace[i].landCount &&
              std::abs(actual.vy-trace[i].vy)<0.001f,"Prediction diverged after replay");
      require(!stream.reconcile(1,id,i,ack,hero,trace[ack]),"Duplicate snapshot accepted");
      }
    }
  require(trace[32].inJump && trace[100].grounded && trace[100].jumpCount==initial.jumpCount+1 &&
          trace[100].landCount==initial.landCount+1,"Expected one jump and landing");
  require(!stream.record(102,{},17) && !stream.reconcile(1,id,101,101,hero,initial),"Input gap accepted");
  require(stream.reconcile(1,id,101,100,hero,trace[100]) &&
          stream.reconcile(1,id,102,100,hero,initial) && hero.state().jumpCount==initial.jumpCount &&
          !stream.reconcile(1,id,103,99,hero,trace[99]),"Snapshot and input ordering conflated");
  require(stream.reset(2,id,0,0,hero,initial) && stream.record(1,{},17) &&
          !stream.reconcile(1,id,1,1,hero,trace[1]),
          "Teleport retained previous inputs");
  for(uint32_t i=2;i<=64;++i)
    require(stream.record(i,{},17),"History filled early");
  require(!stream.record(65,{},17) && stream.reset(3,{2},0,0,hero,initial) &&
          stream.record(1,{},17) && !stream.reconcile(3,id,1,1,hero,trace[1]),"Body change mixed streams");
  }

void run() {
  Child child[2];
  child[0].launch(0);
  child[1].launch(1);
  Headless server;
  auto& world = server.world;
  require(Resources::selectedBaseFingerprint().empty(),"Unexpected RPG base");
  island_test::checkMovement(world);
  checkPrediction(world);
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
  uint32_t processed[2]{};
  bool jumped[2]{};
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
    const uint32_t epoch = frame<WarpAt ? 1u : 2u;
    if(frame==WarpAt) {
      for(int i=0;i<2;++i) {
        const float tx = (i==0 ? start.feet.x : x)+220.f*std::cos(angle);
        const float tz = (i==0 ? start.feet.z : z)+220.f*std::sin(angle);
        heroes[i].teleport({tx,world.land(tx,tz)+5,tz},start.yaw);
        processed[i] = 0;
        commands[i] = {};
        }
      }
    host.tick(double(frame)/60);
    bool active[2]{};
    for(int slot=0;slot<2;++slot) {
      if(!host.participant(slot))
        continue;
      const int i = int(host.participant(slot))-10;
      require(i==0 || i==1,"Unknown participant");
      active[i] = true;
      commands[i].jump = false;
      Packet p;
      while(host.receive(slot,p)) {
        require(p.size==10 && p.bytes[4]<=2 && p.bytes[9]<=1,"Invalid input");
        if(p.bytes[7]!=epoch)
          continue;
        const int sent = p.bytes[5]+256*p.bytes[6];
        if(sent<=lastInput[i])
          continue;
        lastInput[i] = sent;
        require(p.bytes[8]>processed[i],"Non-monotonic input");
        processed[i] = p.bytes[8];
        if(p.bytes[9] && !jumped[i]) {
          commands[i].jump = true;
          jumped[i] = true;
          }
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
        commands[i].forward = float(p.bytes[4])-1.f;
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
      require(island_test::append(packet,{epoch,uint32_t(frame),processed[i],heroes[i].state()}),
              "Island owner snapshot rejected");
      require(host.send(slot,packet),"Snapshot queue rejected pose");
      peak[i] = std::max(peak[i],host.queuedBytes(slot));
      }
    }
  for(int i=0;i<2;++i) {
    const auto result = readTest<Result>(child[i].fd);
    auto& link = relay[i];
    require(phase[i]==Recovered,"Host never observed the resynchronization round trip");
    require(result.local==poses[i] && heroes[i].state().jumpCount==1,"Owner did not converge");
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
