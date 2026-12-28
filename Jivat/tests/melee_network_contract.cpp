// Fixed-step two-client combat fixture. Only the server resolves damage.
// Packet delivery is simulated so both policies see identical input and loss.
#ifdef MELEE_NETWORK_UDP
#include "network_impairment.h"
#include "session.h"
#include <thread>
#endif
#include "physics/dynamicworld.h"
#include "physics/collisionworld.h"
#include "game/damagecalculator.h"
#include "game/meleedodge.h"
#include "game/meleeparry.h"
#include "game/meleeimpact.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
constexpr unsigned StepMs=20, Capacity=8, Steps=360, Windup=3;
constexpr unsigned Attack[]={20,70,120,170,220,270,320};
enum Outcome { Pending, Miss, Wall, Block, Parry, Hit, Fall, Death };
struct State {
  int hp=100;
  std::array<Outcome,2*std::size(Attack)> outcomes{};
  bool operator==(const State&) const = default;
  };

void require(bool ok,const char* message) {
  if(!ok)
    throw std::runtime_error(message);
  }

// Blade motion relative to each fighter's grip. A client's predicted motion
// never supplies a hit point, target or damage to the server.
MeleeBladeSegment blade(unsigned player,float offset,float phase) {
  const float sign=player==0 ? 1.f : -1.f;
  const float x=sign*(-45.f+60.f*phase);
  return {{x,40,offset},{x,160,offset},{0,0,sign},4.f};
  }

struct Frame {
  unsigned tick;
  MeleeBodyCapsule body;
  MeleeBladeSegment begin[2],end[2];
  unsigned defenceMs;
  bool wall;
  };

Frame pose(unsigned tick) {
  // The target drops guard, finishes the parry window, then a door opens.
  // Later the target steps out of reach and one attacker shifts sideways.
  const float z=tick>220 && tick<245 ? 35.f : 0.f;
  const float offset=tick>270 && tick<295 ? 35.f : 0.f;
  const unsigned guard=tick>=50 && tick<=70 ? (tick-50)*StepMs :
                       tick>=112 && tick<140 ? (tick-112)*StepMs : 1000;
  return {tick,{{0,80,z},{0,120,z},5.f,7u,2u},
          {blade(0,offset,0),blade(1,0,0)},{blade(0,offset,1),blade(1,0,1)},
          guard,tick>=150 && tick<=170};
  }

struct Command {
  unsigned player,number,tick;
  };

struct Client {
  State view;
  unsigned predicted=0,started=0;
  bool swinging=false;
  void animate(unsigned player,unsigned tick) {
    if(!swinging)
      return;
    local=blade(player,0,std::min(1.f,float(tick-started)/float(Windup)));
    if(tick-started>=Windup)
      swinging=false;
    }
  MeleeBladeSegment local{};
  Command input(unsigned player,unsigned number,unsigned tick) {
    require(!swinging,"Overlapping local swings");
    started=tick;
    swinging=true;
    ++predicted;
    local=blade(player,0,0);
    return {player,number,tick+Windup};
    }
  };

struct Server {
  CollisionWorld world;
  std::array<Frame,Capacity> history{};
  int ids[3]{};
  State state;
  MeleeImpact::Posture posture;
  unsigned downUntil=0;
  unsigned applied=0;

  void strike(Command cmd,unsigned now,const Frame& frame) {
    const unsigned index=cmd.number*2+cmd.player;
    auto& result=state.outcomes.at(index);
    if(result!=Pending)
      return;
    require(frame.tick<=now && frame.tick>=cmd.tick,"Invalid history sample");
    if(state.hp==0 || now<downUntil) {
      result=Miss;
      return;
      }
    auto* actor=reinterpret_cast<Npc*>(&ids[cmd.player]);
    auto* target=reinterpret_cast<Npc*>(&ids[2]);
    world.updateShadowBody(target,{frame.body});
    std::unique_ptr<CollisionWorld::CollisionBody> door;
    if(frame.wall) {
      auto at=Tempest::Matrix4x4::mkIdentity();
      at.translate(-25,100,0);
      door=world.addCollisionBody(new JPH::BoxShape({.025f,2.f,1.f},.001f),at,.7f,DynamicWorld::C_Object);
      }
    const auto ms=uint64_t(frame.tick)*StepMs;
    world.updateShadowBlade(actor,cmd.number+1,{frame.begin[cmd.player]},ms-StepMs,0,double(ms));
    world.updateShadowBlade(actor,cmd.number+1,{frame.end[cmd.player]},ms,0,double(ms));
    world.flushShadowBlades();
    const auto contacts=world.takeShadowBladeContacts(actor);
    world.removeShadowBlade(actor);
    require(contacts.size()<=1,"Duplicate contacts");
    if(contacts.empty()) {
      result=Miss;
      return;
      }
    const auto& hit=contacts.front();
    if(hit.world) {
      require(hit.stopsSwing,"Door failed to stop swing");
      result=Wall;
      return;
      }
    require(hit.npc==target,"Wrong melee target");
    MeleeDodge::GuardSituation guard;
    guard.parade=frame.defenceMs<600;
    if(MeleeDodge::guard(guard).blocked) {
      result=MeleeParry::classify(frame.defenceMs,60,600)==MeleeParry::Result::Parry ? Parry : Block;
      return;
      }
    const auto scale=DamageCalculator::meleeMultiplier(hit.speedCmS,2000.f,hit.bladeFraction,hit.surfaceAngleDeg,0);
    state.hp=std::max(0,state.hp-int(std::lround(24.f*scale)));
    ++applied;
    result=Hit;
    const auto impulse=MeleeImpact::impulse(MeleeImpact::Weapon::OneHand,hit.velocityCmS,hit.surfaceAngleDeg);
    if(state.hp==0)
      result=Death;
    else if(posture.hit(impulse.length(),75.f,now*StepMs)) {
      result=Fall;
      downUntil=now+25;
      }
    }
  };

struct Report {
  State state;
  unsigned drops=0, lostStates=0;
  };

using Clock=std::chrono::steady_clock;
Report fight(Server& server,unsigned delay,unsigned loss,bool compensate,std::vector<double>& samples,std::vector<double>& contacts) {
  server.state={};
  server.applied=0;
  server.downUntil=0;
  server.posture.reset();
  Client clients[2];
  std::array<std::vector<Command>,Steps> inbox;
  std::array<State,Steps> snapshots{};
  unsigned drops=0, lostStates=0;
  for(unsigned tick=1;tick<Steps;++tick) {
    for(unsigned p=0;p<2;++p) {
      clients[p].animate(p,tick);
      // Both players strike together first. Alternate subsequent attacks.
      for(unsigned n=0;n<std::size(Attack);++n) {
        if(tick+Windup!=Attack[n] || (n && p!=(n+1)%2))
          continue;
        const auto cmd=clients[p].input(p,n,tick);
        // Resend an edge in three consecutive messages, including duplicates.
        for(unsigned copy=0;copy<3;++copy) {
          if(loss && (cmd.tick+copy+3*p)%loss==0) {
            ++drops;
            continue;
            }
          // Hold a one-step reorder window for the first retry. Never
          // resolve before the predicted swing reaches its contact phase.
          const auto due=std::max(cmd.tick,tick+delay+std::max(copy,1u));
          inbox[due].push_back(cmd);
          }
        }
      }
    const auto start=Clock::now();
    const auto current=pose(tick);
    if(compensate)
      server.history[tick%Capacity]=current;
    if(tick==server.downUntil)
      server.posture.recover(tick*StepMs);
    auto& ready=inbox[tick];
    std::sort(ready.begin(),ready.end(),[](const Command& a,const Command& b) {
      return a.tick!=b.tick ? a.tick<b.tick : a.player<b.player;
      });
    const auto prior=server.state.outcomes;
    for(const auto& cmd:ready) {
      if(cmd.tick>tick || tick-cmd.tick>=Capacity)
        continue;
      const auto& sample=compensate ? server.history[cmd.tick%Capacity] : current;
      require(!compensate || sample.tick==cmd.tick,"Stale history");
      server.strike(cmd,tick,sample);
      }
    snapshots[tick]=server.state;
    const auto end=Clock::now();
    samples.push_back(std::chrono::duration<double,std::micro>(end-start).count());
    if(server.state.outcomes!=prior)
      contacts.push_back(samples.back());
    if(tick>delay)
      for(unsigned p=0;p<2;++p) {
        if(loss && (tick+3*p)%loss==0)
          ++lostStates;
        else
          clients[p].view=snapshots[tick-delay];
        }
    }
  unsigned hits=0;
  for(auto outcome:server.state.outcomes)
    hits+=unsigned(outcome==Hit || outcome==Fall || outcome==Death);
  require(hits==server.applied,"Repeated damage");
  for(const auto& c:clients)
    require(c.predicted==4 && !c.swinging && std::abs(c.local.to.x)==15.f && c.view==server.state,"Client outcome diverged");
  return {server.state,drops,lostStates};
  }
#ifdef MELEE_NETWORK_UDP
// Exercise the selected policy through the same unreliable channel as Island.
// The scripted clients send only a swing number and input tick. The slot binds
// identity. Neither the target nor a hit verdict is accepted from a client.
void loopback(const State& reference) {
  using namespace Jivat::Network;
  Runtime runtime;
  const Compatibility build{42,{1,2,3}};
  Host host("127.0.0.1",2,build);
  for(unsigned i=0;i<200 && !host.ready();++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  require(host.ready(),"Host failed to start");
  NetworkImpairment links[]={NetworkImpairment(host.port()),NetworkImpairment(host.port())};
  Guest guests[]={Guest(host.invite(1,"127.0.0.1:"+std::to_string(links[0].port())),build),
                  Guest(host.invite(2,"127.0.0.1:"+std::to_string(links[1].port())),build)};
  Server server;
  Client clients[2];
  unsigned latest[2]{},received[2]{};
  std::array<std::vector<Command>,Steps> inbox;
  constexpr unsigned Warmup=150;
  for(unsigned i=1;i<Warmup+Steps;++i) {
    for(auto& link:links)
      link.step();
    const double seconds=double(i)*StepMs/1000.;
    host.tick(seconds);
    for(unsigned p=0;p<2;++p) {
      auto& guest=guests[p];
      const auto status=guest.tick(seconds);
      if(i<=Warmup)
        continue;
      require(status==Admission::Accepted,"Guest admission failed");
      const auto now=i-Warmup;
      Packet packet;
      while(guest.receive(packet)) {
        auto& view=clients[p].view;
        require(packet.size==3+view.outcomes.size(),"Truncated combat snapshot");
        const auto tick=unsigned(packet.bytes[0])+256u*packet.bytes[1];
        if(tick<=latest[p])
          continue;
        latest[p]=tick;
        view.hp=packet.bytes[2];
        for(size_t k=0;k<view.outcomes.size();++k) {
          require(packet.bytes[3+k]<=Death,"Invalid combat result");
          view.outcomes[k]=Outcome(packet.bytes[3+k]);
          }
        }
      clients[p].animate(p,now);
      for(unsigned n=0;n<std::size(Attack);++n) {
        const auto press=Attack[n]-Windup;
        if((n && p!=(n+1)%2) || now<press || now>=press+3)
          continue;
        if(now==press)
          clients[p].input(p,n,now);
        packet.size=3;
        packet.bytes[0]=uint8_t(n);
        packet.bytes[1]=uint8_t(press);
        packet.bytes[2]=uint8_t(press>>8);
        require(guest.send(packet),"Swing send failed");
        }
      }
    if(i<=Warmup)
      continue;
    const auto now=i-Warmup;
    server.history[now%Capacity]=pose(now);
    if(now==server.downUntil)
      server.posture.recover(now*StepMs);
    for(int slot=0;slot<2;++slot) {
      const auto p=host.participant(slot)-1;
      require(p<2,"Unbound attacker");
      Packet packet;
      while(host.receive(slot,packet)) {
        require(packet.size==3,"Invalid swing");
        const auto n=unsigned(packet.bytes[0]);
        const unsigned press=unsigned(packet.bytes[1])+256u*packet.bytes[2];
        const auto contact=press+Windup;
        require(n<std::size(Attack) && contact==Attack[n] && (!n || p==(n+1)%2),"Invalid attack slot");
        if(press>now || now>contact+Capacity-1)
          continue;
        ++received[p];
        // Six ticks allow either client's first retransmission to arrive.
        inbox[std::max(now,contact+6)].push_back({p,n,contact});
        }
      }
    auto& ready=inbox[now];
    std::sort(ready.begin(),ready.end(),[](auto a,auto b){return a.player<b.player;});
    for(const auto& cmd:ready) {
      const auto& sample=server.history[cmd.tick%Capacity];
      require(sample.tick==cmd.tick,"Expired combat pose");
      server.strike(cmd,now,sample);
      }
    Packet state;
    state.size=uint16_t(3+server.state.outcomes.size());
    state.bytes[0]=uint8_t(now);
    state.bytes[1]=uint8_t(now>>8);
    state.bytes[2]=uint8_t(server.state.hp);
    for(size_t k=0;k<server.state.outcomes.size();++k)
      state.bytes[3+k]=uint8_t(server.state.outcomes[k]);
    for(int slot=0;slot<2;++slot)
      require(host.send(slot,state),"State send failed");
    }
  require(server.state==reference,"UDP attack result differs from control");
  for(unsigned p=0;p<2;++p) {
    require(clients[p].predicted==4 && clients[p].view==server.state && received[p]>4 &&
            links[p].lost && links[p].reordered && links[p].duplicated,"UDP client failed convergence");
    std::printf("guest=%u hp=%d last_tick=%u inputs=%u lost=%u reordered=%u duplicated=%u\n",
                p,clients[p].view.hp,latest[p],received[p],links[p].lost,links[p].reordered,links[p].duplicated);
    }
  }
#endif
}

int main() try {
  Server server;
  std::vector<double> samples,contacts;
  samples.reserve(Steps*100);
  const auto reference=fight(server,0,0,false,samples,contacts).state;
  for(const auto outcome:reference.outcomes)
    std::printf("%d ",int(outcome));
  std::printf("hp=%d\n",reference.hp);
  require(reference.outcomes[0]==Hit && reference.outcomes[1]==Fall &&
          reference.outcomes[2]==Block && reference.outcomes[5]==Parry &&
          reference.outcomes[6]==Wall && reference.outcomes[9]==Hit &&
          reference.outcomes[10]==Fall && reference.outcomes[13]==Death && reference.hp==0,"Incomplete control fight");
  for(unsigned delay:{1u,5u})
    for(unsigned loss:{0u,10u})
      for(bool compensate:{false,true}) {
        samples.clear();
        contacts.clear();
        Report result;
        for(int i=0;i<100;++i)
          result=fight(server,delay,loss,compensate,samples,contacts);
        unsigned different=0,disputed=0;
        for(size_t i=0;i<reference.outcomes.size();++i) {
          const auto a=reference.outcomes[i],b=result.state.outcomes[i];
          if(a==b) continue;
          ++different;
          if(a==Block || b==Block || a==Parry || b==Parry)
            ++disputed;
          }
        require(!contacts.empty(),"No contact timing samples");
        std::sort(contacts.begin(),contacts.end());
        std::sort(samples.begin(),samples.end());
        std::printf("rtt=%u loss_period=%u input_drops=%u/24 state_drops=%u/%u history_bytes=%zu different=%u disputed=%u hp=%d step_us_p50=%.3f p95=%.3f max=%.3f contact_p95=%.3f\n",
                    delay*2*StepMs,loss,result.drops,result.lostStates,2*(Steps-1-delay),compensate ? sizeof(server.history) : size_t(0),
                    different,disputed,result.state.hp,samples[samples.size()/2],samples[samples.size()*95/100],samples.back(),contacts[contacts.size()*95/100]);
        require(!compensate || result.state==reference,"History failed to match control");
        require(!loss || result.drops>0,"No actual packet loss");
        }
#ifdef MELEE_NETWORK_UDP
  loopback(reference);
#endif
  return 0;
  }
catch(const std::exception& e) {
  std::fprintf(stderr,"Melee network: %s\n",e.what());
  return 1;
  }
