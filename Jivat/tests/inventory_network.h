#pragma once

#include "session.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <thread>

// Three real loopback guests. A round is one batch of simultaneous intents.
// Empty strings mean silence, including a deliberately withheld receipt.
class InventoryLink final {
  using Guest = Jivat::Network::Guest;
  using Packet = Jivat::Network::Packet;
  using Batch = std::array<std::string,3>;

  public:
    InventoryLink() {
      for(int i=0;i<200 && !host.ready();++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      check(host.ready(),"Inventory invitation clock did not advance");
      for(uint32_t id=1;id<=guests.size();++id)
        reconnect(id);
      }

    void disconnect(uint32_t id) {
      auto& peer = guests.at(id-1);
      check(peer && slot(id)>=0,"Missing inventory participant");
      peer.reset();
      for(int i=0;i<360 && slot(id)>=0;++i)
        tick();
      check(slot(id)<0,"Server retained disconnected participant");
      }

    void reconnect(uint32_t id) {
      auto& peer = guests.at(id-1);
      check(!peer && slot(id)<0,"Duplicate inventory participant");
      peer = std::make_unique<Guest>(host.invite(id,"127.0.0.1:"+std::to_string(host.port())),build);
      for(int i=0;i<360;++i)
        if(tick() && slot(id)>=0)
          return;
      throw std::runtime_error("Inventory admission timed out");
      }

    template<class Resolve>
    Batch round(const Batch& requests,Resolve resolve) {
      for(size_t i=0;i<guests.size();++i)
        if(!requests[i].empty())
          check(guests[i] && guests[i]->send(packet(requests[i])),"Inventory request send failed");

      Batch received;
      Packet data;
      for(int i=0;i<120 && received!=requests;++i) {
        tick();
        for(int s=0;s<int(guests.size());++s)
          while(host.receive(s,data)) {
            const auto index = host.participant(s)-1;
            accept(received.at(index),requests.at(index),data);
            }
        }
      check(received==requests,"Inventory request batch incomplete");

      // Only the admitted sender identifies the actor. Resolve in participant
      // order after the whole batch arrives, independent of OS packet ordering.
      Batch expected, replies;
      for(uint32_t id=1;id<=guests.size();++id) {
        if(received[id-1].empty())
          continue;
        auto& reply = expected[id-1];
        reply = resolve(id,received[id-1]);
        if(!reply.empty())
          check(host.send(slot(id),packet(reply)),"Inventory receipt send failed");
        }

      // Poll every guest, including observers, even when all ACKs were lost.
      for(int i=0;i<120 && (i<4 || replies!=expected);++i) {
        tick();
        for(size_t g=0;g<guests.size();++g)
          while(guests[g] && guests[g]->receive(data))
            accept(replies[g],expected[g],data);
        }
      check(replies==expected,"Inventory replies incomplete");
      return replies;
      }

  private:
    static void check(bool valid,const char* message) {
      if(!valid)
        throw std::runtime_error(message);
      }

    static Packet packet(const std::string& value) {
      Packet data;
      check(value.size()<=data.bytes.size(),"Inventory packet too large");
      data.size = uint16_t(value.size());
      std::copy(value.begin(),value.end(),data.bytes.begin());
      return data;
      }

    static void accept(std::string& result,const std::string& expected,const Packet& data) {
      check(result.empty(),"Unexpected duplicate inventory packet");
      result.assign(reinterpret_cast<const char*>(data.bytes.data()),data.size);
      check(result==expected,"Inventory packet reached wrong participant or changed in transit");
      }

    int slot(uint32_t id) const {
      for(int s=0;s<int(guests.size());++s)
        if(host.participant(s)==id)
          return s;
      return -1;
      }

    bool tick() {
      using Jivat::Network::Admission;
      const double now = double(++frame)/60.;
      host.tick(now);
      bool ready = true;
      for(auto& peer:guests)
        if(peer) {
          const auto state = peer->tick(now);
          check(state==Admission::Pending || state==Admission::Accepted,"Inventory guest dropped");
          ready &= state==Admission::Accepted;
          }
      return ready;
      }

    Jivat::Network::Runtime runtime;
    const Jivat::Network::Compatibility build{42,{1,2,3}};
    Jivat::Network::Host host{"127.0.0.1",3,build};
    std::array<std::unique_ptr<Guest>,3> guests;
    unsigned frame = 0;
  };
