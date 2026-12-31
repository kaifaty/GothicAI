#include "skinblock.h"

#include "engineconstants.h"
#include "worldchunkbinary.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace SkinBlock {
namespace {
using P = PackedMesh;
using Vec3 = Tempest::Vec3;
using Span = std::span<const uint8_t>;
enum class Kind { Skin, Attachment, Morph };

// SKB1: rig, skin and attachment counts, then skins and named attachments in
// source order. Meshlet count determines every GPU stream length. Bump the
// revision for packing, vertex layout or material record changes.
constexpr uint32_t magic = 0x31424b53;
constexpr size_t maxBytes = 256u*1024*1024;
constexpr size_t maxParts = 4096;
constexpr size_t maxEntries = 65536;
static_assert(std::endian::native==std::endian::little && sizeof(Vec3)==12);
static_assert(sizeof(P::Vertex)==36 && sizeof(P::VertexA)==108 && sizeof(P::Cluster)==16);
static_assert(P::MaxVert==64 && P::MaxPrim==64 && sizeof(wcb::Material)==88);

void check(bool valid, const char* reason) {
  if(!valid)
    throw std::runtime_error(reason);
  }

template<class T> bool finite3(const T& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
  }

bool bounds(const Vec3& lo, const Vec3& hi) {
  return finite3(lo) && finite3(hi) && lo.x<=hi.x && lo.y<=hi.y && lo.z<=hi.z;
  }

void validateSource(const asset::StaticMesh& mesh) {
  check(mesh.positions.size()<=maxEntries && mesh.sub_meshes.size()<=maxEntries,"oversized skin source");
  for(auto& p:mesh.positions)
    check(finite3(p),"invalid skin position");
  for(auto& sub:mesh.sub_meshes) {
    for(auto& w:sub.wedges)
      check(w.index<mesh.positions.size() && finite3(w.normal) && std::isfinite(w.texture.x) &&
            std::isfinite(w.texture.y),"invalid skin wedge");
    for(auto& triangle:sub.triangles)
      for(auto index:triangle.wedges)
        check(index<sub.wedges.size(),"invalid skin triangle");
    }
  }

// The last four bytes of a partial meshlet carry its triangle and vertex
// counts. Check both draw paths against each other, including the degenerate
// tail of the 32-bit stream, before any of these indices can reach the GPU.
void validateIndices(const P& mesh, size_t i) {
  const auto* local = mesh.indices8.data()+i*P::MaxPrim*4;
  const auto* global = mesh.indices.data()+i*P::MaxInd;
  const auto* last = local+(P::MaxPrim-1)*4;
  const size_t base = i*P::MaxVert;
  const size_t triangles = last[3]==0 ? size_t(P::MaxPrim) : last[2];
  if(last[3]!=0)
    check(triangles>0 && triangles<P::MaxPrim && last[3]<=P::MaxVert &&
          last[0]==local[0] && last[1]==local[0],"invalid skin meshlet header");
  size_t used = 0;
  for(size_t t=0;t<triangles;++t) {
    check(local[t*4+3]==0,"invalid skin triangle padding");
    for(size_t j=0;j<3;++j) {
      const auto index = local[t*4+j];
      check(index<P::MaxVert && global[t*3+j]==base+index,"invalid skin draw index");
      used = std::max(used,size_t(index)+1);
      }
    }
  check(last[3]==0 || last[3]==used,"invalid skin meshlet vertex count");
  for(size_t j=triangles*3;j<P::MaxInd;++j)
    check(global[j]==base+triangles,"invalid skin draw padding");
  if(!mesh.verticesId.empty())
    for(size_t j=0;j<P::MaxVert;++j)
      check((mesh.verticesId[base+j]!=UINT32_MAX)==(j<used),"invalid skin vertex mapping");
  }

void validate(const P& mesh, size_t sources, size_t palette) {
  const auto [lo,hi] = mesh.bbox();
  check(bounds(lo,hi),"invalid skin bounds");
  for(size_t i=0;i<mesh.meshletBounds.size();++i) {
    const auto& c = mesh.meshletBounds[i];
    check(finite3(c.pos) && std::isfinite(c.r) && c.r>=0,"invalid skin meshlet bounds");
    validateIndices(mesh,i);
    }
  auto finite=[](const auto& a) {
    for(float f:a)
      check(std::isfinite(f),"invalid skin vertex");
    };
  for(auto& v:mesh.vertices) {
    finite(v.norm);
    finite(v.uv);
    finite(v.pos);
    }
  for(auto id:mesh.verticesId)
    check(id==UINT32_MAX || id<sources,"invalid source vertex");
  for(size_t i=0;i<mesh.verticesA.size();++i) {
    auto& v = mesh.verticesA[i];
    finite(v.norm);
    finite(v.uv);
    const bool padding = mesh.verticesId[i]==UINT32_MAX;
    float sum = 0;
    for(size_t j=0;j<4;++j) {
      finite(v.pos[j]);
      check(v.boneId[j]<palette && v.weights[j]>=0 && v.weights[j]<=1,"invalid skin influence");
      sum += v.weights[j];
      }
    check(padding ? sum==0 : std::abs(sum-1.f)<1e-5f,"invalid skin weight sum");
    }
  size_t offset = 0;
  for(auto& sub:mesh.subMeshes) {
    check(sub.iboOffset==offset && sub.iboLength%P::MaxInd==0 &&
          sub.iboLength<=mesh.indices.size()-offset,"invalid skin material range");
    offset += sub.iboLength;
    auto& t = sub.texel;
    check(std::isfinite(t.uvPerMetre) && t.uvPerMetre>=0 && bounds(t.min,t.max),"invalid skin texel density");
    auto& m = sub.material;
    for(float f:{m.smooth_angle,m.texture_scale.x,m.texture_scale.y,m.texture_anim_fps,
                 m.texture_anim_map_dir.x,m.texture_anim_map_dir.y,m.detail_object_scale,
                 m.environment_mapping_strength,m.wave_max_amplitude,m.wave_grid_size,
                 m.default_mapping.x,m.default_mapping.y})
      check(std::isfinite(f),"invalid skin material value");
    }
  check(offset==mesh.indices.size(),"incomplete skin material ranges");
  }

struct Writer : wcb::Writer {
  void text(std::string_view s) {
    check(s.size()<=maxEntries && s.find('\0')==s.npos,"invalid skin string");
    u32(uint32_t(s.size()));
    if(!s.empty())
      out.insert(out.end(),s.begin(),s.end());
    }

  template<class T> void stream(const std::vector<T>& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    check(out.size()<=maxBytes && v.size()<=(maxBytes-out.size())/sizeof(T),"oversized skin block");
    if(v.empty())
      return;
    auto p = reinterpret_cast<const uint8_t*>(v.data());
    out.insert(out.end(),p,p+v.size()*sizeof(T));
    }

  void vec(const Vec3& v) { f32(v.x); f32(v.y); f32(v.z); }

  void mesh(const P& m, size_t sources, size_t palette) {
    check(m.meshletBounds.size()<=maxEntries,"oversized skin stream");
    validate(m,sources,palette);
    u32(uint32_t(sources));
    u32(uint32_t(m.meshletBounds.size()));
    u32(uint32_t(m.subMeshes.size()));
    const auto [lo,hi] = m.bbox();
    vec(lo);
    vec(hi);
    stream(m.verticesA);
    stream(m.verticesId);
    stream(m.vertices);
    stream(m.indices);
    stream(m.indices8);
    stream(m.meshletBounds);
    uint32_t index = 0;
    for(auto& sub:m.subMeshes) {
      u32(uint32_t(sub.iboLength));
      u32((sub.alphaTest ? 1u : 0u) | (sub.alphaTestRequired ? 2u : 0u) | (sub.texel.flat ? 4u : 0u));
      f32(sub.texel.uvPerMetre);
      vec(sub.texel.min);
      vec(sub.texel.max);
      std::string strings;
      material(index++,sub.material,strings);
      text(strings);
      check(out.size()<=maxBytes,"oversized skin block");
      }
    }
  };
}

struct Reader {
  Span data;

  Span take(size_t count) {
    check(count<=data.size(),"truncated skin block");
    auto bytes = data.first(count);
    data = data.subspan(count);
    return bytes;
    }

  template<class T> T get() {
    static_assert(std::is_trivially_copyable_v<T>);
    T v;
    std::memcpy(&v,take(sizeof(T)).data(),sizeof(T));
    return v;
    }

  Span text() {
    auto s = take(get<uint32_t>());
    check(s.size()<=maxEntries && std::find(s.begin(),s.end(),0)==s.end(),"invalid skin string");
    return s;
    }

  std::string name() {
    auto s = text();
    return std::string(reinterpret_cast<const char*>(s.data()),s.size());
    }

  template<class T> void stream(std::vector<T>& dst, size_t count) {
    static_assert(std::is_trivially_copyable_v<T>);
    if(count==0)
      return;
    const auto bytes = take(count*sizeof(T));
    dst.resize(count);
    std::memcpy(dst.data(),bytes.data(),bytes.size());
    }

  P mesh(Kind kind, size_t palette) {
    P m;
    const size_t sources = get<uint32_t>();
    const size_t count = get<uint32_t>();
    const size_t materials = get<uint32_t>();
    check(sources<=maxEntries && count<=maxEntries && materials<=maxEntries,"oversized skin stream");
    m.mBbox[0] = get<Vec3>();
    m.mBbox[1] = get<Vec3>();
    if(kind==Kind::Skin)
      stream(m.verticesA,count*P::MaxVert);
    if(kind!=Kind::Attachment)
      stream(m.verticesId,count*P::MaxVert);
    else
      check(sources==0,"unexpected attachment mapping");
    if(kind!=Kind::Skin)
      stream(m.vertices,count*P::MaxVert);
    stream(m.indices,count*P::MaxInd);
    stream(m.indices8,count*P::MaxPrim*4);
    stream(m.meshletBounds,count);
    size_t offset = 0;
    for(size_t i=0;i<materials;++i) {
      auto& sub = m.subMeshes.emplace_back();
      sub.iboOffset = offset;
      sub.iboLength = get<uint32_t>();
      offset += sub.iboLength;
      const auto flags = get<uint32_t>();
      check(flags<=7,"invalid skin material flags");
      sub.alphaTest = (flags&1)!=0;
      sub.alphaTestRequired = (flags&2)!=0;
      sub.texel.flat = (flags&4)!=0;
      sub.texel.uvPerMetre = get<float>();
      sub.texel.min = get<Vec3>();
      sub.texel.max = get<Vec3>();
      const auto record = get<wcb::Material>();
      auto strings = text();
      check(record.source==i && record.switches<=63 && record.zero[0]==0 && record.zero[1]==0 &&
            wcb::materialStringsFit(record,strings.size()),"invalid skin material");
      sub.material = wcb::readMaterial(record,strings);
      }
    validate(m,sources,palette);
    return m;
    }
  };

Bytes encode(const asset::ModelMesh& mesh, std::string_view rig, size_t palette, bool explicitAlphaTest) {
  check(palette<=MaxSkeletalNodes && mesh.meshes.size()<=maxParts && mesh.attachments.size()<=maxParts,
        "invalid skin block dimensions");
  Writer w;
  w.u32(magic);
  w.text(rig);
  w.u32(uint32_t(mesh.meshes.size()));
  w.u32(uint32_t(mesh.attachments.size()));
  for(auto& skin:mesh.meshes) {
    validateSource(skin.mesh);
    check(skin.weights.size()==skin.mesh.positions.size(),"invalid skin weight count");
    for(auto& row:skin.weights) {
      float sum = 0;
      for(auto& v:row) {
        check(v.node_index<palette && finite3(v.position) && v.weight>=0,"invalid skin source influence");
        sum += v.weight;
        }
      check(std::isfinite(sum) && sum>0,"invalid skin source weights");
      }
    w.mesh(P(skin,true),skin.mesh.positions.size(),palette);
    }
  for(auto& [name,attachment]:mesh.attachments) {
    validateSource(attachment);
    w.text(name);
    w.mesh(P(attachment,P::PK_Visual,explicitAlphaTest),0,palette);
    }
  return std::move(w.out);
  }

Mesh decode(Span bytes, std::string_view expectedRig, size_t palette) {
  Reader r{bytes};
  check(bytes.size()<=maxBytes && r.get<uint32_t>()==magic,"invalid skin block header");
  Mesh mesh;
  mesh.rig = r.name();
  check(mesh.rig.empty() || mesh.rig==expectedRig,"skin rig mismatch");
  const size_t skins = r.get<uint32_t>();
  const size_t attachments = r.get<uint32_t>();
  check(palette<=MaxSkeletalNodes && skins<=maxParts && attachments<=maxParts,"invalid skin block dimensions");
  for(size_t i=0;i<skins;++i)
    mesh.skins.push_back(r.mesh(Kind::Skin,palette));
  for(size_t i=0;i<attachments;++i) {
    auto name = r.name();
    mesh.attachments.emplace_back(std::move(name),r.mesh(Kind::Attachment,palette));
    }
  check(r.data.empty(),"trailing skin block data");
  return mesh;
  }

PackedMesh packMorph(const asset::StaticMesh& source) {
  validateSource(source);
  return P(source,P::PK_VisualMorph);
  }

Bytes encodeMorph(size_t sourceVertices, const PackedMesh& packed) {
  const size_t count = packed.meshletBounds.size();
  check(count<=maxEntries && sourceVertices<=maxEntries && packed.subMeshes.size()<=maxEntries &&
        packed.verticesA.empty() && packed.vertices.size()==count*P::MaxVert &&
        packed.verticesId.size()==packed.vertices.size() && packed.indices.size()==count*P::MaxInd &&
        packed.indices8.size()==count*P::MaxPrim*4,"invalid morph geometry streams");
  Writer w;
  w.mesh(packed,sourceVertices,0);
  return std::move(w.out);
  }

PackedMesh decodeMorph(Span bytes) {
  check(bytes.size()<=maxBytes,"oversized morph geometry");
  Reader r{bytes};
  auto mesh = r.mesh(Kind::Morph,0);
  check(r.data.empty(),"trailing morph geometry data");
  return mesh;
  }
}
