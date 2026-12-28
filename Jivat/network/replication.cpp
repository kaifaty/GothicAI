#include "replication.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <stdexcept>

namespace Jivat::Network {
namespace {
using detail::Frame;

// Three little-endian words (sequence, base, retained rows), then changed
// or new poses. The packet length determines the number of complete rows.
constexpr size_t HeaderBytes = 12;
constexpr size_t PoseBytes = 24;
static_assert(HeaderBytes + PoseBytes*Frame{}.rows.size() <= Packet{}.bytes.size());
static_assert(Frame{}.rows.size()<32);

void put(Packet& packet,uint32_t value) {
  for(unsigned i=0;i<4;++i)
    packet.bytes[packet.size++] = uint8_t(value >> (8*i));
  }

uint32_t get(const Packet& packet,size_t& pos) {
  uint32_t value = 0;
  for(unsigned i=0;i<4;++i)
    value |= uint32_t(packet.bytes[pos++]) << (8*i);
  return value;
  }

uint64_t squared(int32_t a,int32_t b) {
  const int64_t delta = int64_t(a)-b;
  const auto magnitude = uint64_t(delta<0 ? -delta : delta);
  return magnitude*magnitude;
  }

Frame visible(std::span<const Pose> world,const Pose& viewer,uint32_t radius) {
  Frame frame;
  std::array<uint64_t,frame.rows.size()> distances{};
  const auto limit = uint64_t(radius)*radius;
  for(auto& pose:world) {
    if(!pose.id)
      throw std::invalid_argument("Unassigned network entity");
    const auto x = squared(pose.x,viewer.x);
    const auto y = squared(pose.y,viewer.y);
    const auto z = squared(pose.z,viewer.z);
    // Compare each component against the remaining budget before summing.
    if(x>limit || y>limit-x || z>limit-x-y)
      continue;
    const auto distance = x+y+z;
    size_t i = 0;
    while(i<frame.count && (distances[i]<distance ||
          (distances[i]==distance && frame.rows[i].id<pose.id)))
      ++i;
    if(i==frame.rows.size())
      continue;
    if(frame.count<frame.rows.size())
      ++frame.count;
    for(size_t j=frame.count-1;j>i;--j) {
      frame.rows[j] = frame.rows[j-1];
      distances[j] = distances[j-1];
      }
    frame.rows[i] = pose;
    distances[i] = distance;
    }
  return frame;
  }

bool canonicalize(Frame& frame) {
  auto begin = frame.rows.begin(), end = begin+frame.count;
  std::sort(begin,end,[](const Pose& a,const Pose& b) { return a.id<b.id; });
  return std::adjacent_find(begin,end,[](const Pose& a,const Pose& b) { return a.id==b.id; })==end;
  }
}

void Publisher::acknowledge(uint32_t sequence) {
  if(sequence==0 || (sequence>confirmed && sequence<=sent))
    confirmed = sequence;
  }

Packet Publisher::snapshot(std::span<const Pose> world,const Pose& viewer,uint32_t radius) {
  if(sent==std::numeric_limits<uint32_t>::max())
    throw std::overflow_error("Snapshot sequence exhausted");
  auto next = visible(world,viewer,radius);
  if(!canonicalize(next))
    throw std::invalid_argument("Duplicate network entity");
  next.sequence = sent+1;
  const auto& base = history[confirmed%history.size()];
  const bool delta = confirmed!=0 && base.sequence==confirmed;
  // Canonical ID order on both peers makes each bit a stable reference
  // into this exact baseline. Omitted entities disappear on commit.
  uint32_t retained = 0;
  Packet packet;
  put(packet,next.sequence);
  put(packet,delta ? confirmed : 0);
  packet.size = HeaderBytes;
  for(auto& pose:next.poses()) {
    if(delta) {
      auto rows = base.poses();
      const auto it = std::find(rows.begin(),rows.end(),pose);
      if(it!=rows.end()) {
        retained |= uint32_t(1) << (it-rows.begin());
        continue;
        }
      }
    put(packet,uint32_t(pose.id.raw));
    put(packet,uint32_t(pose.id.raw>>32));
    put(packet,uint32_t(pose.x));
    put(packet,uint32_t(pose.y));
    put(packet,uint32_t(pose.z));
    put(packet,uint32_t(pose.yaw));
    }
  const auto size = packet.size;
  packet.size = 8;
  put(packet,retained);
  packet.size = size;
  sent = next.sequence;
  history[sent%history.size()] = next;
  return packet;
  }

bool Replica::apply(const Packet& packet) {
  if(packet.size<HeaderBytes || packet.size>packet.bytes.size() || (packet.size-HeaderBytes)%PoseBytes!=0)
    return false;
  size_t pos = 0;
  Frame next;
  next.sequence = get(packet,pos);
  const auto baseline = get(packet,pos);
  const auto retained = get(packet,pos);
  if(next.sequence<=latest || baseline>=next.sequence || (baseline==0 && retained!=0))
    return false;
  if(baseline!=0) {
    const auto& base = history[baseline%history.size()];
    if(needFull || base.sequence!=baseline) {
      needFull = true;
      return false;
      }
    if((retained>>base.count)!=0)
      return false;
    for(size_t i=0;i<base.count;++i)
      if((retained & (uint32_t(1)<<i))!=0)
        next.rows[next.count++] = base.rows[i];
    }
  if((packet.size-pos)/PoseBytes>next.rows.size()-next.count)
    return false;
  while(pos<packet.size) {
    auto& pose = next.rows[next.count++];
    pose.id.raw = get(packet,pos);
    pose.id.raw |= uint64_t(get(packet,pos))<<32;
    if(!pose.id)
      return false;
    pose.x = std::bit_cast<int32_t>(get(packet,pos));
    pose.y = std::bit_cast<int32_t>(get(packet,pos));
    pose.z = std::bit_cast<int32_t>(get(packet,pos));
    pose.yaw = std::bit_cast<int32_t>(get(packet,pos));
    }
  if(!canonicalize(next))
    return false;
  latest = next.sequence;
  history[latest%history.size()] = next;
  needFull = false;
  return true;
  }

std::span<const Pose> Replica::poses() const {
  return history[latest%history.size()].poses();
  }

void Replica::reset() {
  history = {};
  needFull = true;
  }

}
