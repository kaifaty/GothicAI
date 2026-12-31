#include "morphblock.h"

#include "bowdraw.h"
#include "protomesh.h"
#include "sha256.h"
#include "skinblock.h"
#include "worldbinary.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <meshoptimizer.h>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>

namespace MorphBlock {
namespace {
using Tempest::Vec3;
using Tempest::Vec4;
using Span = std::span<const uint8_t>;

constexpr uint32_t Magic = 0x31504d4a; // JMP1
constexpr size_t MaxBlock = 256u<<20, MaxChannels = 4096, MaxFrames = 1u<<20, MaxName = 4096;
static_assert(std::endian::native==std::endian::little && sizeof(Vec3)==12 && sizeof(Vec4)==16);
static_assert(PackedMesh::MaxVert%4==0);

void check(bool valid,const char* reason) {
  if(!valid)
    throw std::runtime_error(reason);
  }

template<class T> bool finite3(const T& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

std::string topology(std::string_view id,Span geometry) {
  check(!id.empty() && id.find('\0')==id.npos,"invalid morph model id");
  Sha256 sha;
  sha.update(id.data(),id.size());
  sha.update("",1);
  sha.update(geometry.data(),geometry.size());
  return sha.finish();
  }

// The shader adds a relative frame offset to an absolute, signed sample
// index. Each channel has one whole row, including seam copies and padding.
size_t indexCount(const PackedMesh& mesh,size_t channels,size_t samples) {
  const size_t n=mesh.vertices.size();
  check(n>0 && n%PackedMesh::MaxVert==0 && mesh.verticesId.size()==n,"invalid morph topology");
  check(channels<=MaxChannels && samples<=MaxBlock/sizeof(Vec4) &&
        channels<=(MaxBlock-samples*sizeof(Vec4))/sizeof(int32_t)/n,"oversized morph streams");
  return n*channels;
  }

void validate(const Data& data) {
  const size_t width=data.mesh.vertices.size();
  check(indexCount(data.mesh,data.channels.size(),data.samples.size())==data.indices.size(),"invalid morph table size");
  size_t base=0;
  for(size_t i=0;i<data.channels.size();++i) {
    auto& m=data.channels[i];
    check(!m.name.empty() && m.name.size()<=MaxName && m.name.find('\0')==m.name.npos,"invalid morph name");
    check(m.numFrames>0 && m.numFrames<=MaxFrames && m.strength.size()==m.numFrames &&
          m.samplesPerFrame<=(data.samples.size()-base)/m.numFrames,"invalid morph frame range");
    check(m.tickPerFrame>0 && m.tickPerFrame<=UINT32_MAX && m.duration<=UINT32_MAX &&
          m.blendIn>=0 && std::isfinite(m.blendIn) && m.blendOut>=0 && std::isfinite(m.blendOut),"invalid morph timing");
    check(m.peak>=0 && std::isfinite(m.peak) && finite3(m.peakAt) && finite3(m.peakMove) &&
          finite3(m.moveMin) && finite3(m.moveMax) &&
          m.moveMin.x<=0 && m.moveMin.y<=0 && m.moveMin.z<=0 &&
          m.moveMax.x>=0 && m.moveMax.y>=0 && m.moveMax.z>=0,"invalid morph bounds");
    for(float s:m.strength)
      check(s>=0 && s<=1,"invalid morph strength");
    check(m.index==i*width,"invalid morph row");
    for(size_t j=0;j<width;++j) {
      auto index=data.indices[m.index+j];
      check(index==-1 || (data.mesh.verticesId[j]!=UINT32_MAX && index>=0 &&
            size_t(index)>=base && size_t(index)<base+m.samplesPerFrame),"invalid morph sample index");
      }
    const size_t end=base+m.samplesPerFrame*m.numFrames;
    for(;base<end;++base) {
      auto& v=data.samples[base];
      check(v.w==0 && v.x>=m.moveMin.x && v.x<=m.moveMax.x && v.y>=m.moveMin.y && v.y<=m.moveMax.y &&
            v.z>=m.moveMin.z && v.z<=m.moveMax.z,"invalid morph sample");
      }
    }
  check(base==data.samples.size(),"invalid morph sample count");
  }

// A bow's string drawn straight back (graphics/mesh/bowdraw): G2 draws the string's middle up and to the
// side, to the arrow its animations hold high over the hand. Copies of the drawn string (S_READY) and of
// its release (S_RELAX) where the middle goes square to the limbs, back as far, to the side only as far as
// the arrow passes the bow; the limbs bend as they do. A separate layer allows blending with the original channels.
static void straightenString(asset::MorphMesh& zmm) {
  const asset::MorphAnimation* ready = nullptr;
  const asset::MorphAnimation* relax = nullptr;
  int32_t                       layer = 0;
  for(auto& a:zmm.animations) {
    if(a.name=="S_READY")
      ready = &a;
    if(a.name=="S_RELAX")
      relax = &a;
    layer = std::max(layer,a.layer);
    }
  const auto& pos = zmm.mesh.positions;
  if(ready==nullptr || ready->vertices.empty() || ready->samples.size()<ready->vertices.size() || pos.empty())
    return;

  // the bow's axes: along the limbs (the longest), across it (the thinnest), back from the grip
  Vec3 lo = Vec3(pos[0].x,pos[0].y,pos[0].z), hi = lo;
  for(auto& p:pos) {
    lo = Vec3(std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z));
    hi = Vec3(std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z));
    }
  const float ext[3] = {hi.x-lo.x, hi.y-lo.y, hi.z-lo.z};
  int along = 0, across = 0;
  for(int i=1; i<3; ++i) {
    if(ext[i]>ext[along])
      along = i;
    if(ext[i]<ext[across])
      across = i;
    }
  const int back = 3-along-across;
  if(along==across)
    return;
  auto comp = [](const asset::Vec3& v, int i) { return i==0 ? v.x : (i==1 ? v.y : v.z); };

  // the string's middle: the vertices drawn the farthest
  const size_t per  = ready->vertices.size();
  float        peak = 0;
  size_t       top  = 0;
  for(size_t k=0; k<per; ++k) {
    auto&       m = ready->samples[k];
    const float d = std::sqrt(m.x*m.x + m.y*m.y + m.z*m.z);
    if(d>peak) {
      peak = d;
      top  = k;
      }
    }
  if(peak<1.f)
    return;
  const float drawn = comp(ready->samples[top],back);
  const float side  = comp(ready->samples[top],across)<0.f ? -BowDraw::StringSide : BowDraw::StringSide;
  if(std::abs(drawn)<1.f)
    return;
  std::unordered_map<uint32_t,float> middle;
  for(size_t k=0; k<per; ++k) {
    auto&       m = ready->samples[k];
    const float d = std::sqrt(m.x*m.x + m.y*m.y + m.z*m.z)/peak;
    const float w = std::clamp((d-0.5f)/0.3f,0.f,1.f);
    if(w>0.f)
      middle[ready->vertices[k]] = w*w*(3.f-2.f*w);
    }

  check(layer<INT32_MAX,"invalid bow morph layer");
  auto straight = [&](asset::MorphAnimation a, const char* name) {
    a.name  = name;
    a.layer = layer+1;
    const size_t n = a.vertices.size();
    for(size_t i=0; n>0 && i<a.samples.size(); ++i) {
      auto it = middle.find(a.vertices[i%n]);
      if(it==middle.end())
        continue;
      auto&       m  = a.samples[i];
      const float b  = comp(m,back);
      float       to[3] = {};
      to[back]   = b;
      to[across] = side*(b/drawn);
      const float w  = it->second;
      m.x += (to[0]-m.x)*w;
      m.y += (to[1]-m.y)*w;
      m.z += (to[2]-m.z)*w;
      }
    return a;
    };
  auto drawnStr = straight(*ready,BowDraw::StringDrawn);
  auto loose    = relax!=nullptr ? std::make_optional(straight(*relax,BowDraw::StringLoose)) : std::nullopt;
  zmm.animations.push_back(std::move(drawnStr));
  if(loose)
    zmm.animations.push_back(std::move(*loose));
  }

struct Writer : wcb::ByteWriter {
  template<class T> void append(const T* values,size_t count) {
    static_assert(std::is_trivially_copyable_v<T>);
    check(out.size()<=MaxBlock && count<=(MaxBlock-out.size())/sizeof(T),"oversized morph block");
    if(count==0) return;
    auto p=reinterpret_cast<const uint8_t*>(values);
    out.insert(out.end(),p,p+count*sizeof(T));
    }
  };

struct Reader {
  Span data;
  Span take(size_t n) {
    check(n<=data.size(),"truncated morph block");
    const auto bytes=data.first(n);
    data=data.subspan(n);
    return bytes;
    }

  template<class T> T get() {
    static_assert(std::is_trivially_copyable_v<T>);
    T v;
    std::memcpy(&v,take(sizeof(T)).data(),sizeof(T));
    return v;
    }

  template<class T> void stream(std::vector<T>& dst,size_t count) {
    static_assert(std::is_trivially_copyable_v<T>);
    if(count==0) return;
    check(count<=data.size()/sizeof(T),"truncated morph stream");
    auto bytes=take(count*sizeof(T));
    dst.resize(count);
    std::memcpy(dst.data(),bytes.data(),bytes.size());
    }
  };
}

Data prepare(asset::MorphMesh zmm) {
  Data data{SkinBlock::packMorph(zmm.mesh),{},{},{}};
  straightenString(zmm);
  size_t samples=0,frames=0;
  for(auto& a:zmm.animations) {
    check(a.frame_count>0 && a.frame_count<=MaxFrames && a.vertices.size()<=MaxBlock/sizeof(Vec4)/a.frame_count &&
          a.samples.size()==a.vertices.size()*a.frame_count,"invalid source morph frame count");
    // Empty channels still allocate one strength value per frame.
    check(a.frame_count<=MaxBlock/sizeof(float)-frames,"oversized morph strength tables");
    frames+=a.frame_count;
    check(std::isfinite(a.duration) && double(a.duration)<=UINT32_MAX && std::isfinite(a.speed),
          "invalid source morph timing");
    if((a.flags&2) || a.duration<=0)
      check(a.speed>0 && double(1.f/a.speed)<=UINT32_MAX,"invalid source morph speed");
    for(auto id:a.vertices)
      check(id<zmm.mesh.positions.size(),"invalid source morph vertex");
    for(auto& v:a.samples)
      check(finite3(v),"invalid source morph sample");
    check(a.samples.size()<=MaxBlock/sizeof(Vec4)-samples,"oversized morph samples");
    samples+=a.samples.size();
    }
  data.indices.reserve(indexCount(data.mesh,zmm.animations.size(),samples));
  data.samples.reserve(samples);
  data.channels.reserve(zmm.animations.size());
  const auto& ids=data.mesh.verticesId;
  const ProtoMesh::VertIdIndex lookup(ids);
  std::vector<int32_t> row;
  std::vector<Vec4> deltas;
  for(auto& a:zmm.animations) {
    ProtoMesh::remap(a,ids,lookup,row,deltas,data.samples.size());
    auto& m=data.channels.emplace_back(ProtoMesh::mkAnimation(a));
    m.index=data.indices.size();
    data.indices.insert(data.indices.end(),row.begin(),row.end());
    data.samples.insert(data.samples.end(),deltas.begin(),deltas.end());

    // The string's middle and its movement at full draw.
    const auto per=a.vertices.size();
    float best=-1;
    for(size_t k=0;k<a.samples.size();++k) {
      auto& sm=a.samples[k];
      const float d=sm.x*sm.x+sm.y*sm.y+sm.z*sm.z;
      if(d<=best) continue;
      best=d;
      auto& at=zmm.mesh.positions[a.vertices[k%per]];
      m.peakAt=Vec3(at.x,at.y,at.z);
      m.peakMove=Vec3(sm.x,sm.y,sm.z);
      }
    }
  validate(data);
  return data;
  }

// JMP1: four header words, ASCII topology digest, packed geometry including
// source vertex IDs, ordered channel records, lossless deltas and dense indices. The
// containing archive verifies the digest of the complete block before decode.
std::vector<uint8_t> encode(asset::MorphMesh source,std::string_view id) {
  const size_t sources=source.mesh.positions.size();
  auto data=prepare(std::move(source));
  const auto geometry=SkinBlock::encodeMorph(sources,data.mesh);
  const auto key=topology(id,geometry);
  Writer w;
  w.u32(Magic);
  w.u32(uint32_t(geometry.size()));
  w.u32(uint32_t(data.channels.size()));
  w.u32(uint32_t(data.samples.size()));
  w.append(key.data(),key.size());
  w.append(geometry.data(),geometry.size());
  for(auto& m:data.channels) {
    w.u32(uint32_t(m.name.size()));
    w.append(m.name.data(),m.name.size());
    w.u32(uint32_t(m.numFrames));
    w.u32(uint32_t(m.samplesPerFrame));
    w.i32(m.layer);
    w.u64(m.tickPerFrame);
    w.u64(m.duration);
    const float scalars[]={m.blendIn,m.blendOut,m.peak};
    const Vec3  vectors[]={m.peakAt,m.peakMove,m.moveMin,m.moveMax};
    w.append(scalars,3);
    w.append(vectors,4);
    w.append(m.strength.data(),m.strength.size());
    }
  if(!data.samples.empty()) {
    std::vector<uint8_t> encoded(meshopt_encodeVertexBufferBound(data.samples.size(),sizeof(Vec4)));
    const size_t size=meshopt_encodeVertexBufferLevel(encoded.data(),encoded.size(),data.samples.data(),
                                                      data.samples.size(),sizeof(Vec4),3,1);
    check(size>0,"cannot encode morph samples");
    w.append(encoded.data(),size);
    }
  w.append(data.indices.data(),data.indices.size());
  return std::move(w.out);
  }

Data decode(Span bytes,std::string_view id) {
  check(bytes.size()<=MaxBlock,"oversized morph block");
  Reader r{bytes};
  check(r.get<uint32_t>()==Magic,"invalid morph block version");
  const auto size=r.get<uint32_t>();
  const auto count=r.get<uint32_t>();
  const auto samples=r.get<uint32_t>();
  const auto key=r.take(64);
  auto geometry=r.take(size);
  check(std::ranges::equal(key,topology(id,geometry)),"morph topology mismatch");
  Data data{SkinBlock::decodeMorph(geometry),{},{},{}};
  const auto indices=indexCount(data.mesh,count,samples);
  data.channels.reserve(count);
  size_t remaining=samples;
  for(size_t i=0;i<count;++i) {
    auto& m=data.channels.emplace_back();
    auto name=r.take(r.get<uint32_t>());
    check(name.size()<=MaxName,"oversized morph name");
    m.name.assign(reinterpret_cast<const char*>(name.data()),name.size());
    m.index=i*data.mesh.vertices.size();
    m.numFrames=r.get<uint32_t>();
    m.samplesPerFrame=r.get<uint32_t>();
    m.layer=r.get<int32_t>();
    m.tickPerFrame=r.get<uint64_t>();
    m.duration=r.get<uint64_t>();
    m.blendIn=r.get<float>();
    m.blendOut=r.get<float>();
    m.peak=r.get<float>();
    m.peakAt=r.get<Vec3>();
    m.peakMove=r.get<Vec3>();
    m.moveMin=r.get<Vec3>();
    m.moveMax=r.get<Vec3>();
    check(m.numFrames>0 && m.numFrames<=MaxFrames && m.samplesPerFrame<=remaining/m.numFrames,
          "invalid morph channel size");
    remaining-=m.samplesPerFrame*m.numFrames;
    r.stream(m.strength,m.numFrames);
    }
  check(remaining==0,"incorrect morph sample count");
  if(samples>0) {
    check(r.data.size()>indices*sizeof(int32_t),"missing morph samples");
    const auto encoded=r.take(r.data.size()-indices*sizeof(int32_t));
    data.samples.resize(samples);
    check(meshopt_decodeVertexBuffer(data.samples.data(),samples,sizeof(Vec4),encoded.data(),encoded.size())==0,
          "invalid morph sample stream");
    }
  r.stream(data.indices,indices);
  check(r.data.empty(),"trailing morph bytes");
  validate(data);
  return data;
  }
}

// The converter and runtime-generated cloth meshes share the same source remap.
ProtoMesh::VertIdIndex::VertIdIndex(const std::vector<uint32_t>& vertId) {
  size_t   nonPadCount = 0;
  uint32_t localMaxId  = 0;
  for(const uint32_t id:vertId) {
    if(id==uint32_t(-1)) {
      padding = true;
      continue;
      }
    if(nonPadCount==0 || id>localMaxId)
      localMaxId = id;
    ++nonPadCount;
    }

  if(nonPadCount==0)
    return;

  maxId = localMaxId;
  if(maxId<DenseMaxHardLimit &&
     uint64_t(maxId)<std::max<uint64_t>(8192u, uint64_t(nonPadCount)*8ull)) {
    dense = true;
    offsets.assign(size_t(maxId)+2u, 0u);
    for(const uint32_t id:vertId) {
      if(id!=uint32_t(-1))
        ++offsets[size_t(id)+1u];
      }
    for(size_t i=1; i<offsets.size(); ++i)
      offsets[i] += offsets[i-1u];
    positions.resize(nonPadCount);
    for(size_t i=0; i<vertId.size(); ++i) {
      const uint32_t id = vertId[i];
      if(id!=uint32_t(-1))
        positions[offsets[size_t(id)]++] = static_cast<uint32_t>(i);
      }
    for(size_t i=offsets.size()-1u; i>0; --i)
      offsets[i] = offsets[i-1u];
    offsets[0] = 0u;
    } else {
    sparse.reserve(nonPadCount);
    for(size_t i=0; i<vertId.size(); ++i) {
      const uint32_t id = vertId[i];
      if(id!=uint32_t(-1))
        sparse.emplace_back(id, static_cast<uint32_t>(i));
      }
    std::sort(sparse.begin(), sparse.end(),
      [](const std::pair<uint32_t,uint32_t>& a, const std::pair<uint32_t,uint32_t>& b) {
        if(a.first!=b.first)
          return a.first<b.first;
        return a.second<b.second;
      });
    }
  }

void ProtoMesh::remap(const asset::MorphAnimation& a,
                      const std::vector<uint32_t>& vertId,
                      std::vector<int32_t>&        remapId,
                      std::vector<Tempest::Vec4>&  samples,
                      size_t idOffset) {
  const VertIdIndex vertIndex(vertId);
  remap(a, vertId, vertIndex, remapId, samples, idOffset);
  }

void ProtoMesh::remap(const asset::MorphAnimation& a,
                      const std::vector<uint32_t>& vertId,
                      const VertIdIndex&           vertIndex,
                      std::vector<int32_t>&        remapId,
                      std::vector<Tempest::Vec4>&  samples,
                      size_t idOffset) {
  const size_t indexSz = ((vertId.size()+3u)/4u)*4u;
  remapId.assign(indexSz, int32_t(-1));

  bool paddingMatched = false;
  for(size_t r=0; r<a.vertices.size(); ++r) {
    const uint32_t id  = a.vertices[r];
    const int32_t  val = static_cast<int32_t>(r+idOffset);
    if(id==uint32_t(-1)) {
      if(vertIndex.padding && !paddingMatched) {
        for(size_t i=0; i<vertId.size(); ++i) {
          if(vertId[i]==uint32_t(-1) && remapId[i]==int32_t(-1))
            remapId[i] = val;
          }
        paddingMatched = true;
        }
      continue;
      }

    if(vertIndex.dense) {
      if(id<=vertIndex.maxId) {
        const uint32_t beg = vertIndex.offsets[size_t(id)];
        const uint32_t end = vertIndex.offsets[size_t(id)+1u];
        if(beg<end && remapId[vertIndex.positions[beg]]==int32_t(-1)) {
          for(uint32_t k=beg; k<end; ++k)
            remapId[vertIndex.positions[k]] = val;
          }
        }
      } else if(!vertIndex.sparse.empty()) {
      auto it = std::lower_bound(vertIndex.sparse.begin(), vertIndex.sparse.end(), id,
        [](const std::pair<uint32_t,uint32_t>& entry, uint32_t target) {
          return entry.first<target;
        });
      if(it!=vertIndex.sparse.end() && it->first==id && remapId[it->second]==int32_t(-1)) {
        for(; it!=vertIndex.sparse.end() && it->first==id; ++it)
          remapId[it->second] = val;
        }
      }
    }

  samples.resize(a.samples.size());
  for(size_t i=0; i<a.samples.size(); ++i) {
    const auto& s = a.samples[i];
    samples[i] = Tempest::Vec4(s.x,s.y,s.z,0.f);
    }
  }

ProtoMesh::Morph ProtoMesh::mkAnimation(const asset::MorphAnimation& a) {
  Morph ret;
  ret.name            = a.name;
  ret.numFrames       = a.frame_count;
  ret.samplesPerFrame = a.samples.size()/a.frame_count;
  ret.layer           = a.layer;
  ret.duration        = uint64_t(a.duration>0 ? a.duration : 0);
  ret.blendIn         = std::abs(a.blend_in);
  ret.blendOut        = std::abs(a.blend_out);  // stored negative: the weight goes down

  if(a.flags&0x2 || a.duration<=0)
    ret.tickPerFrame = size_t(1.f/a.speed); else
    ret.tickPerFrame = size_t(a.duration/float(a.frame_count));

  if(ret.tickPerFrame==0)
    ret.tickPerFrame = 1;

  // how far each frame moves the vertices on average (lip sync picks mouth shapes by it)
  float maxStrength = 0;
  ret.strength.resize(ret.numFrames);
  for(size_t f=0; f<ret.numFrames && ret.samplesPerFrame>0; ++f) {
    float sum = 0;
    for(size_t i=0; i<ret.samplesPerFrame; ++i) {
      auto& s = a.samples[f*ret.samplesPerFrame+i];
      const float d = std::sqrt(s.x*s.x + s.y*s.y + s.z*s.z);
      sum     += d;
      ret.peak = std::max(ret.peak,d);
      ret.moveMin.x = std::min(ret.moveMin.x,s.x);
      ret.moveMin.y = std::min(ret.moveMin.y,s.y);
      ret.moveMin.z = std::min(ret.moveMin.z,s.z);
      ret.moveMax.x = std::max(ret.moveMax.x,s.x);
      ret.moveMax.y = std::max(ret.moveMax.y,s.y);
      ret.moveMax.z = std::max(ret.moveMax.z,s.z);
      }
    ret.strength[f] = sum/float(ret.samplesPerFrame);
    maxStrength     = std::max(maxStrength, ret.strength[f]);
    }
  for(auto& i:ret.strength)
    i = maxStrength>0 ? i/maxStrength : 0;
  return ret;
  }
