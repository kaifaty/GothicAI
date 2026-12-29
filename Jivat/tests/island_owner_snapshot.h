#pragma once

#include "islandhero.h"
#include "session.h"

#include <bit>
#include <cstdint>

namespace island_test {

// Private to the owning guest. The public pose remains quantized.
struct Owner {
  uint32_t epoch,tick,ack;
  island::Hero::State state;
};

constexpr uint16_t OwnerBytes = 12*4;

inline bool validOwnerState(const island::Hero::State& s) {
  for(float v:{s.feet.x,s.feet.y,s.feet.z,s.angle,s.vy,s.depth})
    if((std::bit_cast<uint32_t>(v)&0x7f800000u)==0x7f800000u)
      return false;
  return s.depth>=0 && !(s.grounded && s.inJump);
  }

inline bool append(Jivat::Network::Packet& packet,const Owner& owner) {
  const auto& s = owner.state;
  if(packet.size>packet.bytes.size()-OwnerBytes || !validOwnerState(s))
    return false;
  const uint32_t words[] = {
    owner.epoch,owner.tick,owner.ack,
    std::bit_cast<uint32_t>(s.feet.x),std::bit_cast<uint32_t>(s.feet.y),std::bit_cast<uint32_t>(s.feet.z),
    std::bit_cast<uint32_t>(s.angle),std::bit_cast<uint32_t>(s.vy),std::bit_cast<uint32_t>(s.depth),
    uint32_t(s.grounded) | (uint32_t(s.inJump)<<1),s.jumpCount,s.landCount
    };
  static_assert(sizeof(words)==OwnerBytes);
  for(auto word:words)
    for(unsigned i=0;i<4;++i)
      packet.bytes[packet.size++] = uint8_t(word>>(8*i));
  return true;
  }

inline bool extract(Jivat::Network::Packet& packet,Owner& owner) {
  if(packet.size<OwnerBytes || packet.size>packet.bytes.size())
    return false;
  size_t pos = size_t(packet.size)-OwnerBytes;
  uint32_t words[OwnerBytes/4]{};
  for(auto& word:words)
    for(unsigned i=0;i<4;++i)
      word |= uint32_t(packet.bytes[pos++])<<(8*i);
  if(words[9]>2)
    return false;
  const island::Hero::State state{
    Tempest::Vec3{std::bit_cast<float>(words[3]),std::bit_cast<float>(words[4]),std::bit_cast<float>(words[5])},
    std::bit_cast<float>(words[6]),std::bit_cast<float>(words[7]),std::bit_cast<float>(words[8]),
    words[9]==1,words[9]==2,words[10],words[11]
    };
  if(!validOwnerState(state))
    return false;
  owner = {words[0],words[1],words[2],state};
  packet.size -= OwnerBytes;
  return true;
  }

}
