#include "cookedglb.h"

#include "sha256.h"
#include "worldbinary.h"

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <span>
#include <stdexcept>
#include <type_traits>

namespace CookedGlb {
namespace fs = std::filesystem;
namespace {
using Bytes = std::span<const uint8_t>;
constexpr size_t MaxFile = 512*1024*1024, MaxClips = 65535, MaxText = 4096;
constexpr size_t DigestSize = 64;

// Embedded clips share JCA1's lossless float32 sample layout (xyz, wxyz).
static_assert(std::endian::native==std::endian::little);
static_assert(std::is_trivially_copyable_v<asset::AnimationSample> && sizeof(asset::AnimationSample)==28);

void check(bool valid) {
  if(!valid)
    throw std::runtime_error("invalid prepared glTF skin");
  }

std::string_view chars(Bytes data) {
  return {reinterpret_cast<const char*>(data.data()), data.size()};
  }

struct Writer : wcb::ByteWriter {
  void block(Bytes data) {
    check(data.size()<=MaxFile);
    u32(uint32_t(data.size()));
    check(out.size()<=MaxFile-data.size());
    out.insert(out.end(),data.begin(),data.end());
    }

  void text(std::string_view value) {
    check(!value.empty() && value.size()<=MaxText);
    block({reinterpret_cast<const uint8_t*>(value.data()),value.size()});
    }
  };

struct Reader {
  Bytes data;

  Bytes take(size_t n) {
    check(n<=data.size());
    const auto result=data.first(n);
    data=data.subspan(n);
    return result;
    }

  uint32_t number() {
    return wcb::le32(take(4).data());
    }

  std::string text() {
    const auto size=number();
    check(size>0 && size<=MaxText);
    return std::string(chars(take(size)));
    }

  asset::ModelAnimation clip(size_t palette) {
    asset::ModelAnimation result{};
    result.name=text();
    result.layer=1;
    result.frame_count=number();
    result.fps=std::bit_cast<float>(number());
    result.node_count=number();
    check(result.frame_count>0 && std::isfinite(result.fps) && result.fps>0);
    check(result.node_count>0 && result.node_count<=palette);
    for(uint32_t i=0;i<result.node_count;++i) {
      const auto node=number();
      check(node<palette && (i==0 || result.node_indices.back()<node));
      result.node_indices.push_back(node);
      }
    const auto samples=uint64_t(result.frame_count)*result.node_count;
    check(samples<=data.size()/sizeof(asset::AnimationSample));
    const auto bytes=take(size_t(samples)*sizeof(asset::AnimationSample));
    result.samples.resize(size_t(samples));
    std::memcpy(result.samples.data(),bytes.data(),bytes.size());
    for(const auto& sample:result.samples) {
      const auto& p=sample.position;
      const auto& q=sample.rotation;
      check(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
      check(std::abs(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z-1.f)<1e-4f);
      }
    return result;
    }
  };

GltfSkinnedModel decode(Bytes bytes) {
  check(bytes.size()>=Magic.size()+DigestSize);
  Reader reader{bytes.first(bytes.size()-DigestSize)};
  check(Sha256::hash(chars(reader.data))==chars(bytes.last(DigestSize)));
  check(chars(reader.take(Magic.size()))==Magic);
  GltfSkinnedModel out;
  out.prepared=std::make_unique<GltfSkinnedModel::Prepared>();
  auto& parts=*out.prepared;
  parts.rig=SkinRig::decode(reader.take(reader.number()));
  const auto palette=parts.rig.hierarchy.nodes.size();
  check(palette>0);
  parts.mesh=SkinBlock::decode(reader.take(reader.number()),parts.rig.fingerprint,palette);
  check(parts.mesh.rig==parts.rig.fingerprint && parts.mesh.skins.size()==1 && parts.mesh.attachments.empty());
  // Animation retargeting reads the same ordered hierarchy for source and prepared meshes.
  out.hierarchy=parts.rig.hierarchy;
  out.script.skeleton.name=reader.text();
  const auto idle=reader.number();
  const auto count=reader.number();
  check(idle<=1 && count>0 && count<=MaxClips);
  out.synthesizedIdleOnly=idle!=0;
  for(uint32_t i=0;i<count;++i)
    out.animations.push_back(reader.clip(palette));
  check(reader.data.empty());
  if(out.synthesizedIdleOnly) {
    const auto& clip=out.animations.front();
    check(count==1 && clip.name=="S_RUN" && clip.frame_count==1 &&
          clip.node_count==1 && clip.node_indices.front()==0);
    }
  buildGltfAnimationScript(out);
  return out;
  }

std::vector<uint8_t> encode(const GltfSkinnedModel& model) {
  Writer file;
  file.out.insert(file.out.end(),Magic.begin(),Magic.end());
  file.block(SkinRig::encode(model.hierarchy));
  file.block(SkinBlock::encode(model.mesh,SkinRig::fingerprint(model.hierarchy),model.hierarchy.nodes.size(),true));
  file.text(model.script.skeleton.name);
  file.u32(model.synthesizedIdleOnly ? 1u : 0u);
  check(model.animations.size()<=MaxClips);
  file.u32(uint32_t(model.animations.size()));
  for(const auto& clip:model.animations) {
    file.text(clip.name);
    file.u32(clip.frame_count);
    file.u32(std::bit_cast<uint32_t>(clip.fps));
    file.u32(clip.node_count);
    for(const auto node:clip.node_indices)
      file.u32(node);
    const auto size=clip.samples.size()*sizeof(asset::AnimationSample);
    check(size<=MaxFile && file.out.size()<=MaxFile-size);
    const auto* raw=reinterpret_cast<const uint8_t*>(clip.samples.data());
    file.out.insert(file.out.end(),raw,raw+size);
    }
  check(file.out.size()<=MaxFile-DigestSize);
  const auto hash=Sha256::hash(chars(file.out));
  file.out.insert(file.out.end(),hash.begin(),hash.end());
  return std::move(file.out);
  }
}

bool matches(const fs::path& path) {
  const auto ext=path.extension().string();
  return ext.size()==4 && (ext[1]=='j' || ext[1]=='J') && (ext[2]=='s' || ext[2]=='S') && (ext[3]=='k' || ext[3]=='K');
  }

GltfSkinnedModel read(const fs::path& path) {
  try {
    std::ifstream in;
    in.exceptions(std::ios::badbit|std::ios::failbit);
    in.open(path,std::ios::binary|std::ios::ate);
    const auto size=std::streamoff(in.tellg());
    check(size>0 && uint64_t(size)<=MaxFile);
    std::vector<uint8_t> data(static_cast<size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()),size);
    return decode(data);
    }
  catch(const std::exception& e) {
    throw std::runtime_error(path.string()+": "+e.what());
    }
  }

void cook(const fs::path& glb, const fs::path& output) {
  if(!matches(output) || matches(glb))
    throw std::runtime_error("expected a GLB input and a .jsk output");
  const auto data=encode(loadGltfSkinnedModel(glb));
  if(!output.parent_path().empty())
    fs::create_directories(output.parent_path());
  auto temp=output;
  temp+=".next-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
  auto* file=::_wfopen(temp.c_str(),L"wbx");
#else
  auto* file=std::fopen(temp.c_str(),"wbx");
#endif
  if(!file)
    throw std::runtime_error("cannot stage prepared glTF skin: "+temp.string());
  const bool written=std::fwrite(data.data(),1,data.size(),file)==data.size();
  const bool closed=std::fclose(file)==0;
  try {
    if(!written || !closed)
      throw std::runtime_error("cannot write prepared glTF skin: "+temp.string());
    (void)read(temp);
    fs::rename(temp,output);
    }
  catch(...) {
    std::error_code ignored;
    fs::remove(temp,ignored);
    throw;
    }
  }
}
