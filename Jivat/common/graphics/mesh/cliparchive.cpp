#include "cliparchive.h"

#include "engineconstants.h"
#include "sha256.h"
#include "worldbinary.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace {
// JCA1 stores the existing float32 pose (xyz, wxyz) without another codec.
static_assert(std::endian::native==std::endian::little && sizeof(asset::Vec3)==12);
static_assert(std::is_trivially_copyable_v<asset::AnimationSample> && sizeof(asset::AnimationSample)==28);

void check(bool valid) {
  if(!valid) throw std::runtime_error("invalid animation archive");
  }

struct Reader {
  std::string_view data;

  std::string_view take(size_t n) {
    check(n<=data.size());
    const auto bytes=data.substr(0,n);
    data.remove_prefix(n);
    return bytes;
    }

  uint32_t number() {
    return wcb::le32(reinterpret_cast<const uint8_t*>(take(4).data()));
    }

  std::string text() {
    const auto n=number();
    check(n<=ClipArchive::MaxText);
    return std::string(take(n));
    }
  };
}

std::shared_ptr<const ClipArchive> ClipArchive::open(const std::filesystem::path& file,std::string_view fingerprint) {
  auto out=std::shared_ptr<ClipArchive>(new ClipArchive());
  auto& in=out->stream;
  in.exceptions(std::ios::failbit|std::ios::badbit);
  in.open(file,std::ios::binary|std::ios::ate);
  const auto length=std::streamoff(in.tellg());
  // Pose data precedes the index. The footer locates and checks the index alone.
  constexpr size_t footerSize=4+64+Magic.size();
  check(length>=std::streamoff(footerSize));
  in.seekg(length-std::streamoff(footerSize));
  char footer[footerSize];
  in.read(footer,sizeof(footer));
  Reader tail{{footer,footerSize}};
  const size_t size=tail.number();
  const auto checksum=tail.take(64);
  check(tail.data==Magic && size<=MaxIndex && size+footerSize<=uint64_t(length));
  out->indexSize=size+footerSize;
  out->payloadSize=uint64_t(length)-out->indexSize;
  in.seekg(std::streamoff(out->payloadSize));
  std::string bytes(size,'\0');
  in.read(bytes.data(),std::streamsize(size));
  check(Sha256::hash(bytes)==checksum);
  Reader r{bytes};
  check(r.take(64)==fingerprint);
  const auto count=r.number();
  check(count<=MaxClips && count<=r.data.size()/88);
  out->index.reserve(count);
  uint64_t offset=0;
  for(uint32_t i=0;i<count;++i) {
    auto key=r.text();
    check(key.ends_with(".MAN") && (i==0 || out->index.back().first<key));
    auto& clip=out->index.emplace_back(std::move(key),Clip{}).second;
    clip.name=r.text();
    clip.layer=r.number();
    clip.frameCount=r.number();
    clip.fps=std::bit_cast<float>(r.number());
    const auto nodes=r.number();
    check(nodes<=MaxSkeletalNodes && std::isfinite(clip.fps) && (nodes==0 || clip.fps>0));
    clip.offset=offset;
    clip.bytes=uint64_t(nodes)*clip.frameCount*sizeof(asset::AnimationSample);
    check(clip.bytes<=MaxBlock && clip.bytes<=out->payloadSize-offset);
    offset+=clip.bytes;
    clip.nodeIndex.reserve(nodes);
    for(uint32_t n=0;n<nodes;++n) {
      const auto node=r.number();
      check(node<MaxSkeletalNodes);
      clip.nodeIndex.push_back(node);
      }
    if(nodes && clip.nodeIndex.front()==0 && clip.frameCount) {
      auto roots=r.take(size_t(clip.frameCount)*sizeof(asset::Vec3));
      clip.roots.resize(clip.frameCount);
      std::memcpy(clip.roots.data(),roots.data(),roots.size());
      }
    clip.digest=r.take(64);
    }
  check(offset==out->payloadSize && r.data.empty());
  return out;
  }

const ClipArchive::Clip* ClipArchive::find(std::string_view key) const {
  auto it=std::lower_bound(index.begin(),index.end(),key,[](const auto& entry,std::string_view value) {
    return entry.first<value;
    });
  return it!=index.end() && it->first==key ? &it->second : nullptr;
  }

std::vector<asset::AnimationSample> ClipArchive::read(const Clip& clip) const {
  check(clip.offset<=payloadSize && clip.bytes<=payloadSize-clip.offset && clip.bytes<=MaxBlock &&
        clip.bytes==uint64_t(clip.frameCount)*clip.nodeIndex.size()*sizeof(asset::AnimationSample));
  std::vector<asset::AnimationSample> values(size_t(clip.bytes/sizeof(asset::AnimationSample)));
  if(!values.empty()) {
    std::lock_guard lock(cursor);
    stream.clear();
    stream.seekg(std::streamoff(clip.offset));
    stream.read(reinterpret_cast<char*>(values.data()),std::streamsize(clip.bytes));
    }
  Sha256 sha;
  if(!values.empty()) sha.update(values.data(),size_t(clip.bytes));
  if(sha.finish()!=clip.digest)
    throw std::runtime_error("damaged animation pose block: "+clip.name);
  return values;
  }

void ClipArchive::verify() const {
  for(const auto& record:index) read(record.second);
  }

size_t ClipArchive::cpuBytes() const {
  size_t total=sizeof(*this)+index.capacity()*sizeof(index[0]);
  for(const auto& [key,clip]:index)
    total+=key.capacity()+clip.name.capacity()+clip.digest.capacity()+
           clip.nodeIndex.capacity()*sizeof(uint32_t)+clip.roots.capacity()*sizeof(asset::Vec3);
  return total;
  }
