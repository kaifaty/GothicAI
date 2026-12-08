#include "loadprobe.h"
#include "skeleton.h"

#include <cassert>

#include "resources.h"

using namespace Tempest;

Skeleton::Skeleton(const asset::ModelHierarchy& src, const Animation* anim, std::string_view name)
      :fileName(name), anim(anim) {
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Skeleton);
  bbox   [0] = {src.bbox.min.x, src.bbox.min.y, src.bbox.min.z};
  bbox   [1] = {src.bbox.max.x, src.bbox.max.y, src.bbox.max.z};

  bboxCol[0] = {src.collision_bbox.min.x, src.collision_bbox.min.y, src.collision_bbox.min.z};
  bboxCol[1] = {src.collision_bbox.max.x, src.collision_bbox.max.y, src.collision_bbox.max.z};

  nodes.resize(src.nodes.size());
  tr.resize(src.nodes.size());

  for(size_t i=0;i<nodes.size();++i) {
    Node& n = nodes[i];
    auto& s = src.nodes[i];

    n.name   = s.name;
    n.parent = s.parent_index == -1 ? size_t(-1) : size_t(s.parent_index);

    auto transposed_transform = s.transform;
    std::memcpy(reinterpret_cast<void*>(&n.tr),reinterpret_cast<const void*>(&transposed_transform),sizeof(n.tr));
    }
  assert(nodes.size()<=Resources::MAX_NUM_SKELETAL_NODES);
  for(auto& i:tr)
    i.identity();

  for(size_t i=0;i<nodes.size();++i) {
    if(nodes[i].parent>=i && nodes[i].parent!=size_t(-1)) {
      ordered=false;
      break;
      }
    }
  for(size_t i=0;i<nodes.size();++i)
    if(nodes[i].parent==size_t(-1))
      rootNodes.push_back(i);

  auto tr = src.root_translation;
  rootTr = Vec3{tr.x,tr.y,tr.z};

  for(auto& i:nodes)
    if(i.parent==size_t(-1)) {
      i.tr.translate(rootTr);
      }
  for(const auto& n:nodes) {
    const float* d = n.tr.data();
    if(d[3]!=0.f || d[7]!=0.f || d[11]!=0.f || d[15]!=1.f) {
      nodesAffine = false;
      break;
      }
    }
  std::vector<std::string> nodeNames;
  std::vector<size_t>      nodeParents;
  nodeNames.reserve(nodes.size());
  nodeParents.reserve(nodes.size());
  for(const auto& n:nodes) {
    nodeNames.push_back(n.name);
    nodeParents.push_back(n.parent);
    }
  profile    = SkeletonProfile::detect(nodeNames, nodeParents);
  BIP01_HEAD = findRole(BoneRole::Head);
  mkSkeleton();
  if(LoadProbe::enabled()) LoadProbe::Startup::Scope::bytes(LoadProbe::Startup::Skeleton,probeCpuBytes());
  }

size_t Skeleton::findNode(std::string_view name, size_t def) const {
  if(name.empty())
    return def;
  for(size_t i=0;i<nodes.size();++i)
    if(nodes[i].name==name)
      return i;
  return def;
  }

size_t Skeleton::findRole(BoneRole role, size_t def) const {
  return profile.find(role, def);
  }

size_t Skeleton::findRootNode() const {
  for(size_t i=0;i<nodes.size();++i)
    if(nodes[i].parent==size_t(-1))
      return i;
  return size_t(-1);
  }

const Animation::Sequence* Skeleton::sequence(std::string_view name) const {
  if(anim!=nullptr)
    return anim->sequence(name);
  return nullptr;
  }

void Skeleton::debug() const {
  if(anim!=nullptr)
    anim->debug();
  }

std::string_view Skeleton::defaultMesh() const {
  if(anim!=nullptr)
    return anim->defaultMesh();
  return "";
  }

float Skeleton::colisionHeight() const {
  return std::fabs(bboxCol[1].y-bboxCol[0].y);
  }

void Skeleton::mkSkeleton() {
  Matrix4x4 m;
  m.identity();
  mkSkeleton(m,size_t(-1));
  }

void Skeleton::mkSkeleton(const Tempest::Matrix4x4 &mt, size_t parent) {
  for(size_t i=0; i<nodes.size(); ++i){
    if(nodes[i].parent!=parent)
      continue;
    tr[i] = mt;
    tr[i].mul(nodes[i].tr);
    mkSkeleton(tr[i],i);
    }
  }


size_t Skeleton::probeCpuBytes() const {
  return sizeof(*this)+nodes.capacity()*sizeof(Node)+rootNodes.capacity()*sizeof(size_t)+tr.capacity()*sizeof(tr[0]);
  }
