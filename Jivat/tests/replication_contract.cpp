#include "interpolation.h"
#include "replication.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <stdexcept>

using namespace Jivat::Network;

static void require(bool result,const char* message) {
  if(!result)
    throw std::runtime_error(message);
  }

static void checkInterpolation() {
  Interpolation remote;
  const Pose start{{1},-10,20,40,170};
  const Pose end{{1},50,0,-20,-170};
  const Pose other{{2},90,30,70,0};
  require(!remote.sample(0) && !remote.push(1,1,{}),"Empty timeline produced a pose");
  require(remote.push(1,10,start) && remote.push(1,12,end),"Valid poses rejected");
  require(!remote.push(1,11,start) && !remote.push(1,12,start) && !remote.push(1,13,other),
          "Stale, duplicate or wrong body accepted");
  require(remote.sample(9)==start && remote.sample(13)==end,"Remote pose extrapolated");
  require(remote.sample(10.5)==Pose{{1},5,15,25,175},"Fractional tick missed the shortest turn");
  require(remote.push(2,13,start) && !remote.push(1,14,end) && remote.sample(12)==start,
          "Teleport blended with the previous timeline");
  require(remote.push(3,0,other) && remote.sample(0)==other,"Body change retained the old pose");
  for(uint32_t tick=1;tick<=20;++tick)
    require(remote.push(3,tick,Pose{{2},int32_t(tick),0,0,0}),"Timeline stopped accepting poses");
  require(remote.sample(0)==Pose{{2},5,0,0,0} && remote.sample(18)==Pose{{2},18,0,0,0},
          "Timeline eviction broke sample order");
  }

int main() try {
  checkInterpolation();
  Publisher host;
  Replica guest;
  const Pose viewer{{1},0,0,0,0};
  std::array<Pose,2> world{{{{0x100000002ull},-10,20,0,-90},{{3},0,0,50,45}}};
  auto send = [&] { return host.snapshot(world,viewer,50); };
  auto matches = [&] {
    auto poses = guest.poses();
    return poses.size()==2 && poses[0]==world[1] && poses[1]==world[0];
    };

  const auto late = send();
  world[0].x += 2;
  const auto full = send();
  require(guest.apply(full) && matches(),"Late join missed a change");
  require(!guest.apply(late) && !guest.apply(full) && matches(),"Old or duplicated full replaced state");
  host.acknowledge(guest.acknowledgement());
  const auto unchanged = send();
  require(unchanged.size==12 && guest.apply(unchanged) && matches(),"Unchanged rows were not retained");

  // Both updates refer to the same acknowledged full, even though the client
  // has already installed an unacknowledged snapshot.
  ++world[0].x;
  const auto dropped = send();
  ++world[0].x;
  const auto delta = send();
  require(delta.size<full.size && guest.apply(delta) && matches(),"Lost update broke the next delta");
  host.acknowledge(guest.acknowledgement());
  world[0].x = -51;
  const auto leave = send();
  require(guest.apply(leave) && guest.poses().size()==1 && guest.poses()[0]==world[1],"Area exit retained entity");
  require(!guest.apply(dropped) && guest.poses().size()==1,"Reordered packet resurrected entity");
  host.acknowledge(guest.acknowledgement());
  world[0].x = 0;
  require(guest.apply(send()) && matches(),"Area re-entry lost or duplicated entity");
  host.acknowledge(guest.acknowledgement());

  Replica lost;
  const auto missing = send();
  require(!lost.apply(missing) && lost.acknowledgement()==0,"Missing base did not request resync");
  guest.reset();
  require(!guest.apply(delta) && guest.poses().empty(),"Reset lost sequence fence");
  require(!guest.apply(missing) && guest.acknowledgement()==0,"Reset retained stale base");
  host.acknowledge(guest.acknowledgement());
  world[1].yaw = -65;
  require(guest.apply(send()) && matches(),"Full resync missed latest change");
  host.acknowledge(guest.acknowledgement());
  for(int i=0;i<20;++i)
    send();
  require(lost.apply(send()) && lost.poses().size()==2,"Evicted base did not produce a full snapshot");

  auto broken = send();
  --broken.size;
  require(!guest.apply(broken) && matches(),"Truncated snapshot partially committed");
  const auto removed = host.snapshot({},viewer,50);
  require(guest.apply(removed) && guest.poses().empty(),"Deletion retained stale rows");
  require(!guest.apply(full) && !guest.apply(leave) && guest.poses().empty(),"Stale state after deletion");

  std::array<Pose,32> crowd{};
  for(size_t i=0;i<crowd.size();++i)
    crowd[i] = {{crowd.size()-i},int32_t((crowd.size()-i)/2),0,0,0};
  // Place two equidistant entities on the capacity boundary, larger ID first.
  const auto bounded = host.snapshot(crowd,viewer,100);
  require(bounded.size==588 && guest.apply(bounded) && guest.poses().size()==24,"Snapshot cap failed");
  for(size_t i=0;i<24;++i)
    require(guest.poses()[i].id.raw==i+1,"Nearest-first selection or ID tie break failed");
  std::reverse(crowd.begin(),crowd.end());
  host.acknowledge(guest.acknowledgement());
  const auto same = host.snapshot(crowd,viewer,100);
  require(same.size==12 && guest.apply(same),"Input order changed selected entities");

  const auto lo = std::numeric_limits<int32_t>::min();
  const auto hi = std::numeric_limits<int32_t>::max();
  const Pose far{{2},lo,lo,0,0};
  const Pose origin{{1},hi,hi,0,0};
  require(guest.apply(host.snapshot({&far,1},origin,std::numeric_limits<uint32_t>::max())) &&
          guest.poses().empty(),"Squared distance overflow selected a remote entity");
  std::puts("Replication passed: late join, delta loss, stale deletion, resync, area transitions and bounded selection");
  return 0;
  }
catch(const std::exception& e) {
  std::fprintf(stderr,"Replication failure: %s\n",e.what());
  return 1;
  }
