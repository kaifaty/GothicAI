#include "skinrig.h"

#include "engineconstants.h"
#include "sha256.h"
#include "worldbinary.h"

#include <array>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using Tempest::Matrix4x4;
constexpr std::string_view Magic = "JSR1";
constexpr size_t MaxName = 4096;

void check(bool valid) {
  if(!valid)
    throw std::runtime_error("invalid skin rig");
  }

// Walk parents before their children, without changing the order stored in the rig.
std::vector<size_t> parentOrder(const asset::ModelHierarchy& src) {
  check(src.nodes.size()<=MaxSkeletalNodes);
  std::array<uint8_t,MaxSkeletalNodes> state{};
  std::vector<size_t> order;
  order.reserve(src.nodes.size());
  const auto visit = [&](auto& self, size_t i) -> void {
    if(state[i]==2)
      return;
    check(state[i]==0);
    state[i]=1;
    const auto parent=src.nodes[i].parent_index;
    if(parent!=-1) {
      check(size_t(parent)<src.nodes.size());
      self(self,size_t(parent));
      }
    state[i]=2;
    order.push_back(i);
    };
  for(size_t i=0;i<src.nodes.size();++i)
    visit(visit,i);
  return order;
  }

struct Writer : wcb::ByteWriter {
  void scalar(float v) {
    check(std::isfinite(v));
    u32(std::bit_cast<uint32_t>(v));
    }

  void vec(const asset::Vec3& v) {
    scalar(v.x);
    scalar(v.y);
    scalar(v.z);
    }

  void matrix(const Matrix4x4& m) {
    for(unsigned i=0;i<4;++i)
      for(unsigned j=0;j<4;++j)
        scalar(m[i][j]);
    }

  // Compatibility depends on the ordered local pose, not exporter metadata or bounds.
  void layout(const asset::ModelHierarchy& src) {
    out.insert(out.end(),Magic.begin(),Magic.end());
    u32(uint32_t(src.nodes.size()));
    vec(src.root_translation);
    for(const auto& n:src.nodes) {
      i32(n.parent_index);
      check(n.name.size()<=MaxName);
      u32(uint32_t(n.name.size()));
      out.insert(out.end(),n.name.begin(),n.name.end());
      matrix(std::bit_cast<Matrix4x4>(n.transform));
      }
    }
  };

struct Reader {
  std::span<const uint8_t> data;

  std::string_view take(size_t n) {
    check(n<=data.size());
    const auto result=std::string_view(reinterpret_cast<const char*>(data.data()),n);
    data=data.subspan(n);
    return result;
    }

  uint32_t number() {
    return wcb::le32(reinterpret_cast<const uint8_t*>(take(4).data()));
    }

  float scalar() {
    const auto v=std::bit_cast<float>(number());
    check(std::isfinite(v));
    return v;
    }

  asset::Vec3 vec() {
    return {scalar(),scalar(),scalar()};
    }

  Matrix4x4 matrix() {
    Matrix4x4 m;
    for(unsigned i=0;i<4;++i)
      for(unsigned j=0;j<4;++j)
        m[i][j]=scalar();
    return m;
    }
  };

std::string digest(std::span<const uint8_t> bytes) {
  return Sha256::hash({reinterpret_cast<const char*>(bytes.data()),bytes.size()});
  }
}

Tempest::Matrix4x4 SkinRig::localTransform(const asset::ModelHierarchyNode& node, const asset::Vec3& offset) {
  auto local=std::bit_cast<Matrix4x4>(node.transform);
  if(node.parent_index==-1)
    local.translate(offset.x,offset.y,offset.z);
  return local;
  }

SkeletonProfile SkinRig::detectProfile(const asset::ModelHierarchy& src) {
  std::vector<std::string> names;
  std::vector<size_t> parents;
  names.reserve(src.nodes.size());
  parents.reserve(src.nodes.size());
  for(const auto& n:src.nodes) {
    names.push_back(n.name);
    parents.push_back(size_t(n.parent_index));
    }
  return SkeletonProfile::detect(names,parents);
  }

std::string SkinRig::fingerprint(const asset::ModelHierarchy& src) {
  // Hash source order verbatim. Source skeletons can contain unreachable nodes.
  // Prepared records require a valid tree at both encode and decode.
  Writer w;
  w.layout(src);
  return digest(w.out);
  }

std::vector<uint8_t> SkinRig::encode(const asset::ModelHierarchy& src) {
  const auto order=parentOrder(src);
  Writer w;
  w.layout(src);
  w.vec(src.bbox.min);
  w.vec(src.bbox.max);
  w.vec(src.collision_bbox.min);
  w.vec(src.collision_bbox.max);

  std::vector<Matrix4x4> bind(src.nodes.size());
  for(const size_t i:order) {
    const auto& n=src.nodes[i];
    bind[i]=n.parent_index==-1 ? Matrix4x4::mkIdentity() : bind[size_t(n.parent_index)];
    bind[i].mul(localTransform(n,src.root_translation));
    }
  for(auto& m:bind) {
    w.matrix(m);
    m.inverse();
    w.matrix(m);
    }

  const auto profile=detectProfile(src);
  w.u32(uint32_t(SkeletonProfile::RoleCount));
  for(size_t i=0;i<SkeletonProfile::RoleCount;++i)
    w.u32(uint32_t(profile.find(BoneRole(i))));
  return std::move(w.out);
  }

SkinRig::Rig SkinRig::decode(std::span<const uint8_t> bytes) {
  Reader r{bytes};
  check(r.take(Magic.size())==Magic);
  const auto count=r.number();
  check(count<=MaxSkeletalNodes);
  Rig rig;
  auto& src=rig.hierarchy;
  src.root_translation=r.vec();
  src.nodes.resize(count);
  for(auto& n:src.nodes) {
    const auto parent=std::bit_cast<int32_t>(r.number());
    check(parent==-1 || size_t(parent)<count);
    n.parent_index=int16_t(parent);
    const auto length=r.number();
    check(length<=MaxName);
    n.name=r.take(length);
    n.transform=std::bit_cast<asset::Mat4>(r.matrix());
    }
  parentOrder(src);
  rig.fingerprint=digest(bytes.first(bytes.size()-r.data.size()));
  src.bbox={r.vec(),r.vec()};
  src.collision_bbox={r.vec(),r.vec()};
  rig.bind.reserve(count);
  rig.inverseBind.reserve(count);
  for(size_t i=0;i<count;++i) {
    rig.bind.push_back(r.matrix());
    rig.inverseBind.push_back(r.matrix());
    }
  check(r.number()==SkeletonProfile::RoleCount);
  for(size_t i=0;i<SkeletonProfile::RoleCount;++i) {
    const auto node=r.number();
    if(node!=UINT32_MAX) {
      check(node<count);
      rig.profile.set(BoneRole(i),node);
      }
    }
  check(r.data.empty());
  return rig;
  }
