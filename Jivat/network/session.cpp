#include "session.h"

#include <yojimbo.h>
#include <netcode.h>
#include <stdexcept>
#include <ctime>

namespace Jivat::Network {
namespace {
using namespace yojimbo;

constexpr int Timeout = 5;
constexpr int Lifetime = 60;
constexpr int MaxPlayers = 4;
constexpr int Reliable = 0;
constexpr int Unreliable = 1;
enum MessageType { Hello, Decision, Payload, Count };

// Local terminal states only. The reliable decision still carries values 1..3.
Admission disconnectStatus(int reason) {
  switch(reason) {
    case YOJIMBO_CLIENT_DISCONNECT_REASON_INVALID_CONNECT_TOKEN:
    case YOJIMBO_CLIENT_DISCONNECT_REASON_CONNECT_TOKEN_EXPIRED:
      return Admission::InvalidInvitation;
    case YOJIMBO_CLIENT_DISCONNECT_REASON_CONNECTION_REQUEST_TIMED_OUT:
    case YOJIMBO_CLIENT_DISCONNECT_REASON_CONNECTION_RESPONSE_TIMED_OUT:
    case YOJIMBO_CLIENT_DISCONNECT_REASON_CONNECTION_TIMED_OUT:
      return Admission::TimedOut;
    case YOJIMBO_CLIENT_DISCONNECT_REASON_DISCONNECTED_BY_SERVER:
      return Admission::DisconnectedByHost;
    case YOJIMBO_CLIENT_DISCONNECT_REASON_CONNECTION_DENIED:
      // The pinned netcode sends this only at capacity.
      return Admission::Full;
    default:
      return Admission::Disconnected;
    }
  }


struct HelloMessage final : Message {
  Compatibility version = {};

  template<class Stream>
  bool Serialize(Stream& stream) {
    serialize_bits(stream,version.protocol,32);
    serialize_bytes(stream,version.packages.data(),32);
    return true;
    }
  YOJIMBO_VIRTUAL_SERIALIZE_FUNCTIONS()
  };

struct DecisionMessage final : Message {
  int result = 0;

  template<class Stream>
  bool Serialize(Stream& stream) {
    serialize_int(stream,result,1,3);
    return true;
    }
  YOJIMBO_VIRTUAL_SERIALIZE_FUNCTIONS()
  };

struct PayloadMessage final : Message {
  Packet packet;

  template<class Stream>
  bool Serialize(Stream& stream) {
    serialize_int(stream,packet.size,1,int(packet.bytes.size()));
    serialize_bytes(stream,packet.bytes.data(),packet.size);
    return true;
    }
  YOJIMBO_VIRTUAL_SERIALIZE_FUNCTIONS()
  };

YOJIMBO_MESSAGE_FACTORY_START(Factory,Count);
YOJIMBO_DECLARE_MESSAGE_TYPE(Hello,HelloMessage);
YOJIMBO_DECLARE_MESSAGE_TYPE(Decision,DecisionMessage);
YOJIMBO_DECLARE_MESSAGE_TYPE(Payload,PayloadMessage);
YOJIMBO_MESSAGE_FACTORY_FINISH();

bool replace(Packet& pending,const Packet& packet) {
  if(packet.size==0 || packet.size>packet.bytes.size())
    return false;
  pending = packet;
  return true;
  }

// The server overloads take a slot before the same arguments as the client.
template<class Connection,class... Slot>
void flush(Connection& peer,Packet& pending,Slot... slot) {
  if(pending.size==0 || !peer.CanSendMessage(slot...,Unreliable))
    return;
  auto* msg = static_cast<PayloadMessage*>(peer.CreateMessage(slot...,Payload));
  if(msg==nullptr)
    return;
  msg->packet = pending;
  peer.SendMessage(slot...,Unreliable,msg);
  pending.size = 0;
  }

template<class Connection,class... Slot>
bool readPayload(Connection& peer,Packet& packet,Slot... slot) {
  while(auto* msg = peer.ReceiveMessage(slot...,Unreliable)) {
    const bool valid = msg->GetType()==Payload;
    if(valid)
      packet = static_cast<PayloadMessage*>(msg)->packet;
    peer.ReleaseMessage(slot...,msg);
    if(valid)
      return true;
    }
  return false;
  }

struct Peer : Adapter {
  MessageFactory* CreateMessageFactory(Allocator& allocator) override {
    return YOJIMBO_NEW(allocator,Factory,allocator);
    }
  };

ClientServerConfig config() {
  ClientServerConfig c;
  c.timeout = Timeout;
  c.maxConnectTokenLifetime = Lifetime;
  c.networkSimulator = false;
  auto& channel = c.channel[Unreliable];
  channel.type = CHANNEL_TYPE_UNRELIABLE_UNORDERED;
  channel.messageSendQueueSize = 1;
  channel.messageReceiveQueueSize = 16;
  channel.maxMessagesPerPacket = 1;
  return c;
  }

using Key = std::array<uint8_t,NETCODE_KEY_BYTES>;
Key newKey() {
  Key key;
  netcode_random_bytes(key.data(),int(key.size()));
  return key;
  }
}

Runtime::Runtime() {
  if(!InitializeYojimbo())
    throw std::runtime_error("Network initialization failed");
  }

Runtime::~Runtime() {
  ShutdownYojimbo();
  }

struct Host::Impl final : Peer {
  struct Slot {
    Admission state = Admission::Pending;
    double deadline = 0;
    Packet pending = {};
    };
  int capacity;
  std::string bindAddress;
  Compatibility version;
  double now = 0;
  std::time_t started = 0;
  Slot slots[MaxPlayers] = {};
  Key key = newKey();
  yojimbo::Server server;

  Impl(const std::string& address,int capacity,Compatibility version)
    :capacity(capacity),bindAddress(address),version(version),
     server(yojimbo::GetDefaultAllocator(),key.data(),yojimbo::Address(address.c_str()),config(),*this,0) {
    if(!server.Start(capacity))
      throw std::runtime_error("Cannot start network session");
    started = std::time(nullptr);
    }

  ~Impl() override {
    server.Stop();
    }

  void OnServerClientConnected(int i) override {
    slots[i] = {Admission::Pending,now+Timeout};
    }

  void OnServerClientDisconnected(int i) override {
    slots[i] = {};
    }

  void receive(int i) {
    auto& slot = slots[i];
    // Drop any pre-admission traffic before the hello can expose this slot.
    if(slot.state!=Admission::Accepted)
      while(auto* msg = server.ReceiveMessage(i,Unreliable))
        server.ReleaseMessage(i,msg);
    if(slot.state!=Admission::Accepted && now>=slot.deadline) {
      server.DisconnectClient(i);
      return;
      }
    auto* msg = server.ReceiveMessage(i,Reliable);
    if(msg==nullptr)
      return;
    if(slot.state!=Admission::Pending || msg->GetType()!=Hello) {
      server.ReleaseMessage(i,msg);
      server.DisconnectClient(i);
      return;
      }
    auto& remote = static_cast<HelloMessage*>(msg)->version;
    auto result = Admission::Accepted;
    if(version.protocol!=remote.protocol)
      result = Admission::WrongProtocol;
    else if(version.packages!=remote.packages)
      result = Admission::WrongPackages;
    server.ReleaseMessage(i,msg);
    auto* answer = static_cast<DecisionMessage*>(server.CreateMessage(i,Decision));
    if(answer==nullptr) {
      server.DisconnectClient(i);
      return;
      }
    answer->result = int(result);
    server.SendMessage(i,Reliable,answer);
    slot.state = result;
    }
  };

Host::Host(const std::string& address,int capacity,Compatibility version) {
  const yojimbo::Address bind(address.c_str());
  if(!bind.IsValid() || bind.GetType()!=yojimbo::ADDRESS_IPV4 || capacity<1 || capacity>MaxPlayers)
    throw std::invalid_argument("Expected an IPv4 bind address and 1-4 slots");
  impl = std::make_unique<Impl>(address,capacity,version);
  }

Host::~Host() = default;

uint16_t Host::port() const {
  return impl->server.GetAddress().GetPort();
  }

bool Host::ready() const {
  // Netcode rejects tokens issued in or before the server's startup second.
  return std::time(nullptr)>impl->started;
  }

Invitation Host::invite(uint32_t participant,const std::string& publicAddress) const {
  if(!ready())
    throw std::logic_error("Wait for the session to accept invitations");
  auto endpoint = yojimbo::Address(publicAddress.c_str());
  if(participant==0 || !endpoint.IsValid() || endpoint.GetType()!=yojimbo::ADDRESS_IPV4 || endpoint.GetPort()==0)
    throw std::invalid_argument("Expected participant and IPv4 address with port");
  Invitation result{participant,{}};
  static_assert(sizeof(result.token)==NETCODE_CONNECT_TOKEN_BYTES);
  auto internal = impl->bindAddress.c_str();
  auto external = publicAddress.c_str();
  uint8_t data[NETCODE_USER_DATA_BYTES] = {};
  if(netcode_generate_connect_token(1,&external,&internal,Lifetime,Timeout,participant,config().protocolId,
                                    impl->key.data(),data,result.token.data())!=NETCODE_OK)
    throw std::runtime_error("Cannot issue session invitation");
  return result;
  }

void Host::tick(double seconds) {
  auto& server = impl->server;
  impl->now = seconds;
  server.AdvanceTime(seconds);
  server.ReceivePackets();
  for(int i=0;i<impl->capacity;++i) {
    if(!server.IsClientConnected(i))
      continue;
    impl->receive(i);
    if(impl->slots[i].state==Admission::Accepted)
      flush(server,impl->slots[i].pending,i);
    }
  server.SendPackets();
  }

uint32_t Host::participant(int slot) const {
  if(slot<0 || slot>=impl->capacity || impl->slots[slot].state!=Admission::Accepted)
    return 0;
  return uint32_t(impl->server.GetClientId(slot));
  }

bool Host::send(int slot,const Packet& packet) {
  return participant(slot)!=0 && replace(impl->slots[slot].pending,packet);
  }

bool Host::receive(int slot,Packet& packet) {
  return participant(slot)!=0 && readPayload(impl->server,packet,slot);
  }

uint16_t Host::queuedBytes(int slot) const {
  return participant(slot)!=0 ? impl->slots[slot].pending.size : 0;
  }

struct Guest::Impl final : Peer {
  Compatibility version;
  Admission state = Admission::Pending;
  bool sent = false;
  double start = -1;
  Packet pending;
  yojimbo::Client client;

  Impl(Invitation invitation,Compatibility version)
    :version(version),client(yojimbo::GetDefaultAllocator(),yojimbo::Address("0.0.0.0"),config(),*this,0) {
    if(!client.Connect(invitation.participant,invitation.token.data())) {
      if(disconnectStatus(client.GetDisconnectReason())==Admission::InvalidInvitation)
        throw std::invalid_argument("Invalid or expired invitation");
      throw std::runtime_error("Cannot start network client");
      }
    }

  ~Impl() override {
    client.Disconnect();
    }
  };

Guest::Guest(const Invitation& invitation,Compatibility version)
  :impl(std::make_unique<Impl>(invitation,version)) {
  }

Guest::~Guest() = default;

Admission Guest::tick(double seconds) {
  auto& client = impl->client;
  auto& state = impl->state;
  if(state!=Admission::Pending && state!=Admission::Accepted)
    return state;
  if(impl->start<0)
    impl->start = seconds;
  client.AdvanceTime(seconds-impl->start);
  client.ReceivePackets();
  if(client.IsDisconnected()) {
    state = disconnectStatus(client.GetDisconnectReason());
    return state;
    }
  if(client.IsConnected()) {
    if(state!=Admission::Accepted)
      while(auto* msg = client.ReceiveMessage(Unreliable))
        client.ReleaseMessage(msg);
    if(!impl->sent) {
      auto* hello = static_cast<HelloMessage*>(client.CreateMessage(Hello));
      if(hello==nullptr)
        throw std::runtime_error("Cannot allocate admission message");
      hello->version = impl->version;
      client.SendMessage(Reliable,hello);
      impl->sent = true;
      }
    if(auto* msg = client.ReceiveMessage(Reliable)) {
      state = msg->GetType()==Decision && state==Admission::Pending
              ? Admission(static_cast<DecisionMessage*>(msg)->result) : Admission::Disconnected;
      client.ReleaseMessage(msg);
      if(state!=Admission::Accepted) {
        client.Disconnect();
        return state;
        }
      }
    }
  if(state==Admission::Accepted)
    flush(client,impl->pending);
  client.SendPackets();
  return state;
  }

bool Guest::send(const Packet& packet) {
  return impl->state==Admission::Accepted && replace(impl->pending,packet);
  }

bool Guest::receive(Packet& packet) {
  return impl->state==Admission::Accepted && readPayload(impl->client,packet);
  }

uint16_t Guest::queuedBytes() const {
  return impl->state==Admission::Accepted ? impl->pending.size : 0;
  }
}
