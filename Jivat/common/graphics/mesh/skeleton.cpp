#include "loadprobe.h"
#include "skeleton.h"
#include "skinrig.h"

#include <cassert>
#include <stdexcept>

#include "resources.h"

using namespace Tempest;

Skeleton::Skeleton(const asset::ModelHierarchy& src, const Animation* anim, std::string_view name)
      :Skeleton(src,anim,name,nullptr) {
  }

Skeleton::Skeleton(const SkinRig::Rig& rig, const Animation* anim, std::string_view name)
      :Skeleton(rig.hierarchy,anim,name,&rig) {
  }

Skeleton::Skeleton(const asset::ModelHierarchy& src, const Animation* anim, std::string_view name, const SkinRig::Rig* rig)
      :fileName(name), anim(anim) {
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Skeleton);
  if(rig && rig->bind.size()!=src.nodes.size())
    throw std::runtime_error("invalid rig bind count");
  bbox   [0] = {src.bbox.min.x, src.bbox.min.y, src.bbox.min.z};
  bbox   [1] = {src.bbox.max.x, src.bbox.max.y, src.bbox.max.z};

  bboxCol[0] = {src.collision_bbox.min.x, src.collision_bbox.min.y, src.collision_bbox.min.z};
  bboxCol[1] = {src.collision_bbox.max.x, src.collision_bbox.max.y, src.collision_bbox.max.z};

  nodes.resize(src.nodes.size());

  for(size_t i=0;i<nodes.size();++i) {
    Node& n = nodes[i];
    auto& s = src.nodes[i];

    n.name   = s.name;
    n.parent = size_t(s.parent_index);
    n.tr     = SkinRig::localTransform(s,src.root_translation);
    }
  assert(nodes.size()<=Resources::MAX_NUM_SKELETAL_NODES);

  for(size_t i=0;i<nodes.size();++i) {
    if(nodes[i].parent>=i && nodes[i].parent!=size_t(-1)) {
      ordered=false;
      break;
      }
    }
  for(size_t i=0;i<nodes.size();++i)
    if(nodes[i].parent==size_t(-1))
      rootNodes.push_back(i);

  const auto& offset = src.root_translation;
  rootTr = Vec3{offset.x,offset.y,offset.z};

  for(const auto& n:nodes) {
    const float* d = n.tr.data();
    if(d[3]!=0.f || d[7]!=0.f || d[11]!=0.f || d[15]!=1.f) {
      nodesAffine = false;
      break;
      }
    }
  if(rig) {
    fingerprint = rig->fingerprint;
    profile = rig->profile;
    tr      = rig->bind;
    } else {
    fingerprint = SkinRig::fingerprint(src);
    profile = SkinRig::detectProfile(src);
    tr.resize(nodes.size(),Matrix4x4::mkIdentity());
    mkSkeleton();
    }
  BIP01_HEAD = findRole(BoneRole::Head);
  rebuildNodeIndex();
  if(LoadProbe::enabled()) LoadProbe::Startup::Scope::bytes(LoadProbe::Startup::Skeleton,probeCpuBytes());
  }

uint32_t Skeleton::hashBoneName(std::string_view name) noexcept {
  uint32_t h = 2166136261u;
  for(const char c : name) {
    h ^= static_cast<unsigned char>(c);
    h *= 16777619u;
    }
  h ^= h >> 16;
  h *= 0x7feb352du;
  h ^= h >> 15;
  h *= 0x846ca68bu;
  h ^= h >> 16;
  return h;
  }

void Skeleton::setNodeName(size_t index, std::string name) {
  if(index >= nodes.size())
    return;
  if(nodes[index].name == name)
    return;
  nodes[index].name = std::move(name);
  invalidateNodeIndex();
  }

void Skeleton::invalidateNodeIndex() noexcept {
  nodeNameIndexValid = false;
  }

void Skeleton::rebuildNodeIndex() {
  nodeNameIndex.clear();
  nodeNameIndexCount = nodes.size();
  nodeNameMask       = 0;
  nodeNameIndexValid = true;

  if(nodes.empty() || nodes.size() > (size_t(1) << 30))
    return;

  size_t nonEmpty = 0;
  for(const auto& n : nodes)
    if(!n.name.empty())
      ++nonEmpty;
  if(nonEmpty == 0)
    return;

  size_t cap = 16;
  while(cap / 2 < nonEmpty)
    cap <<= 1;

  nodeNameIndex.assign(cap, NameHashSlot{});
  nodeNameMask = static_cast<uint32_t>(cap - 1);

  for(size_t i = 0; i < nodes.size(); ++i) {
    const auto& name = nodes[i].name;
    if(name.empty())
      continue;
    const uint32_t h    = hashBoneName(name);
    uint32_t       slot = h & nodeNameMask;
    while(nodeNameIndex[slot].index != EmptyNode) {
      if(nodeNameIndex[slot].hash == h && nodes[nodeNameIndex[slot].index].name == name)
        break; // Preserve first-match priority on duplicate bone names.
      slot = (slot + 1u) & nodeNameMask;
      }
    if(nodeNameIndex[slot].index == EmptyNode) {
      nodeNameIndex[slot].hash  = h;
      nodeNameIndex[slot].index = static_cast<uint32_t>(i);
      }
    }
  }

size_t Skeleton::findNode(std::string_view name, size_t def) const {
  if(name.empty() || nodes.empty())
    return def;
  if(nodeNameIndexValid && nodes.size() == nodeNameIndexCount && !nodeNameIndex.empty()) {
    const uint32_t h    = hashBoneName(name);
    uint32_t       slot = h & nodeNameMask;
    for(size_t probed = 0; probed < nodeNameIndex.size(); ++probed) {
      const auto& e = nodeNameIndex[slot];
      if(e.index == EmptyNode)
        return def;
      if(e.hash == h) {
        const auto& candidate = nodes[e.index].name;
        if(candidate == name)
          return size_t(e.index);
        if(hashBoneName(candidate) != e.hash)
          break; // Node name was mutated in-place; fall back to linear scan.
        }
      slot = (slot + 1u) & nodeNameMask;
      }
    }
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
  const size_t n = nodes.size();
  if(n == 0)
    return;

  Matrix4x4 identity;
  identity.identity();

  if(ordered) {
    for(size_t i = 0; i < n; ++i) {
      const size_t p = nodes[i].parent;
      tr[i] = (p == size_t(-1)) ? identity : tr[p];
      tr[i].mul(nodes[i].tr);
      }
    return;
    }

  constexpr size_t   kStackNodes = 256;
  constexpr uint32_t kNone       = uint32_t(-1);

  std::array<uint32_t, kStackNodes> stackFirst;
  std::array<uint32_t, kStackNodes> stackNext;
  std::array<uint32_t, kStackNodes> stackQueue;
  std::vector<uint32_t>             heapBuf;

  uint32_t* firstChild  = stackFirst.data();
  uint32_t* nextSibling = stackNext.data();
  uint32_t* queue       = stackQueue.data();
  if(n > kStackNodes) {
    heapBuf.resize(n * 3u);
    firstChild  = heapBuf.data();
    nextSibling = heapBuf.data() + n;
    queue       = heapBuf.data() + n * 2u;
    }

  std::fill_n(firstChild, n, kNone);
  size_t qHead = 0;
  size_t qTail = 0;

  for(size_t i = n; i > 0; --i) {
    const size_t idx = i - 1;
    const size_t p   = nodes[idx].parent;
    if(p < n) {
      nextSibling[idx] = firstChild[p];
      firstChild[p]    = static_cast<uint32_t>(idx);
      }
    }

  for(size_t i = 0; i < n; ++i) {
    if(nodes[i].parent == size_t(-1)) {
      tr[i] = identity;
      tr[i].mul(nodes[i].tr);
      queue[qTail++] = static_cast<uint32_t>(i);
      }
    }

  while(qHead < qTail) {
    const uint32_t p = queue[qHead++];
    for(uint32_t c = firstChild[p]; c != kNone; c = nextSibling[c]) {
      tr[c] = tr[p];
      tr[c].mul(nodes[c].tr);
      queue[qTail++] = c;
      }
    }
  }


size_t Skeleton::probeCpuBytes() const {
  return sizeof(*this)+fingerprint.capacity()+nodes.capacity()*sizeof(Node)+rootNodes.capacity()*sizeof(size_t)+
         tr.capacity()*sizeof(tr[0])+nodeNameIndex.capacity()*sizeof(NameHashSlot)+
         reachRigSlot.cachedBytes()+footIkRigSlot.cachedBytes()+
         aimWalkRigSlot.cachedBytes()+bowDrawRigSlot.cachedBytes()+
         gazeRigSlot.cachedBytes()+flinchRigSlot.cachedBytes()+
         leanRigSlot.cachedBytes()+aimRigSlot.cachedBytes()+
         quiverHandRigSlot.cachedBytes()+xsomaBindSlot.cachedBytes()+hitZonesSlot.cachedBytes()+
         hitZonesFitSlot.cachedBytes()+motionMatchMapSlot.cachedBytes();
  }
