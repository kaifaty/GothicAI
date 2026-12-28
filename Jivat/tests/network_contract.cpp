#include "network_impairment.h"
#include "session.h"

#include <cstdio>
#include <thread>
#include <chrono>

using namespace Jivat::Network;

static void require(bool result,const char* message) {
  if(!result)
    throw std::runtime_error(message);
  }

static std::string endpoint(uint16_t port) {
  return "127.0.0.1:"+std::to_string(port);
  }

int main() try {
  Runtime runtime;
  Compatibility build{42,{1,2,3}};
  Host host("127.0.0.1",2,build);
  const auto address = endpoint(host.port());
  for(int i=0;i<200 && !host.ready();++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  require(host.ready(),"Invitation clock did not advance");
  bool refused = false;
  try {
    Guest missing({},build);
    }
  catch(const std::invalid_argument&) {
    refused = true;
    }
  require(refused,"Missing invitation accepted");
  unsigned frame = 0;
  auto step = [&]() {
    double time = double(++frame)/60.;
    host.tick(time);
    return time;
    };
  auto check = [&](Compatibility other,Admission expected) {
    Guest guest(host.invite(5,address),other);
    auto state = Admission::Pending;
    for(int i=0;i<360 && state==Admission::Pending;++i) {
      state = guest.tick(step());
      require(host.participant(0)==0 && host.participant(1)==0,"Admitted incompatible peer");
      }
    require(state==expected,"Missing compatibility refusal");
    step();
    };
  auto other = build;
  ++other.protocol;
  check(other,Admission::WrongProtocol);
  other = build;
  ++other.packages.back();
  check(other,Admission::WrongPackages);
  NetworkImpairment relay{host.port()};
  Guest a(host.invite(7,endpoint(relay.port())),build);
  Guest b(host.invite(8,address),build);
  auto pair = [&](Guest& second,int ticks) {
    auto firstResult = Admission::Pending;
    auto secondResult = Admission::Pending;
    for(int i=0;i<ticks;++i) {
      relay.step();
      double time = step();
      firstResult = a.tick(time);
      secondResult = second.tick(time);
      }
    require(firstResult==Admission::Accepted && secondResult==Admission::Accepted,"Two clients failed admission");
    const auto x = host.participant(0), y = host.participant(1);
    require((x==7 && y==8) || (x==8 && y==7),"Wrong participant binding");
    };
  pair(b,150);
  {
    Guest extra(host.invite(9,address),build);
    Admission state = Admission::Pending;
    for(int i=0;i<120 && state==Admission::Pending;++i) {
      pair(b,1);
      state = extra.tick(double(frame)/60.);
      }
    require(state==Admission::Full,"Full session did not reject client");
    }
  for(int i=0;i<360;++i) {
    relay.step();
    require(a.tick(step())==Admission::Accepted,"Healthy participant dropped");
    }
  require(host.participant(0)+host.participant(1)==7,"Silent peer retained its slot");
  Guest reconnect(host.invite(8,address),build);
  pair(reconnect,120);
  require(relay.delayed && relay.lost && relay.reordered && relay.duplicated,"Incomplete impairment profile");
  std::puts("Network admission, compatibility, capacity, timeout, reconnect and impaired UDP passed");
  return 0;
  }
catch(const std::exception& e) {
  std::fprintf(stderr,"Network failure: %s\n",e.what());
  return 1;
  }
