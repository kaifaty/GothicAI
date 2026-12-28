#include "quiverhand.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

#include "ikmath.h"
#include "skeleton.h"

using namespace Tempest;
using namespace IkMath;

struct QuiverHand::Rig final {
  struct Span final {
    uint32_t offset = 0;
    uint32_t count  = 0;
    };

  size_t                pelvis = size_t(-1), upper = size_t(-1), fore = size_t(-1), hand = size_t(-1), finger = size_t(-1);
  Span                  upperTree, foreTree, handTree;
  std::vector<uint16_t> treeData;

  std::span<const uint16_t> view(Span s) const noexcept {
    return s.count == 0 ? std::span<const uint16_t>{}
                        : std::span<const uint16_t>(treeData.data() + s.offset, s.count);
    }

  size_t memoryBytes() const noexcept {
    return sizeof(*this) + treeData.capacity() * sizeof(uint16_t);
    }
  };

std::shared_ptr<const QuiverHand::Rig> QuiverHand::buildRig(const Skeleton* sk) {
  if(sk==nullptr || sk->nodes.empty() || sk->nodes.size()>size_t(std::numeric_limits<uint16_t>::max()))
    return nullptr;

  const auto& nodes = sk->nodes;
  auto find = [&](std::string_view name) {
    for(size_t i=0; i<nodes.size(); ++i)
      if(nodes[i].name==name)
        return i;
    return size_t(-1);
    };
  auto isUnder = [&](size_t id, size_t root) {
    for(size_t i=id, steps=0; i<nodes.size() && steps<nodes.size(); i=nodes[i].parent, ++steps)
      if(i==root)
        return true;
    return false;
    };
  auto hasRootPath = [&](size_t id) {
    size_t i = id;
    for(size_t steps=0; i<nodes.size() && steps<nodes.size(); i=nodes[i].parent, ++steps)
      {}
    return i>=nodes.size();
    };

  const size_t pelvis = find("BIP01 PELVIS");
  const size_t upper  = find("BIP01 R UPPERARM");
  const size_t fore   = find("BIP01 R FOREARM");
  const size_t hand   = find("BIP01 R HAND");
  const size_t finger = find("BIP01 R FINGER0");
  if(pelvis==size_t(-1) || upper==size_t(-1) || fore==size_t(-1) || hand==size_t(-1))
    return nullptr;
  if(!hasRootPath(pelvis) || !hasRootPath(upper) || !hasRootPath(fore) || !hasRootPath(hand) ||
     (finger!=size_t(-1) && !hasRootPath(finger)))
    return nullptr;
  if(!isUnder(fore,upper) || !isUnder(hand,fore))
    return nullptr;

  size_t totalElems = 0;
  for(size_t i=0; i<nodes.size(); ++i) {
    if(isUnder(i,upper))
      ++totalElems;
    if(isUnder(i,fore))
      ++totalElems;
    if(isUnder(i,hand))
      ++totalElems;
    }

  auto built = std::make_shared<Rig>();
  built->pelvis = pelvis;
  built->upper  = upper;
  built->fore   = fore;
  built->hand   = hand;
  built->finger = finger;
  built->treeData.reserve(totalElems);

  auto appendTree = [&](size_t root) -> Rig::Span {
    const uint32_t offset = uint32_t(built->treeData.size());
    for(size_t i=0; i<nodes.size(); ++i)
      if(isUnder(i,root))
        built->treeData.push_back(uint16_t(i));
    return {offset, uint32_t(built->treeData.size()) - offset};
    };

  built->upperTree = appendTree(upper);
  built->foreTree  = appendTree(fore);
  built->handTree  = appendTree(hand);
  return built;
  }

std::shared_ptr<const QuiverHand::Rig> QuiverHand::cachedRig(const Skeleton* sk) {
  if(sk==nullptr)
    return nullptr;
  return sk->quiverHandRigCache().getOrBuild<Rig>([sk](size_t& outBytes) {
    auto built = buildRig(sk);
    outBytes = built ? built->memoryBytes() : 0;
    return built;
    });
  }

bool QuiverHand::isValidFor(const Skeleton* sk) {
  return cachedRig(sk)!=nullptr;
  }

void QuiverHand::setSkeleton(const Skeleton* sk) {
  *this = QuiverHand();
  rig = cachedRig(sk);
  }

bool QuiverHand::update(const Input& i) {
  if(rig==nullptr)
    return false;
  const bool was = in.weight>0.f;
  in = i;
  if(!(in.weight>0.f))
    missNow = -1;
  return was || in.weight>0.f;
  }

void QuiverHand::apply(Matrix4x4* tr, size_t numBones) {
  if(rig==nullptr || !(in.weight>0.f))
    return;
  const auto& r         = *rig;
  const auto  upperSpan = r.view(r.upperTree);
  const auto  foreSpan  = r.view(r.foreTree);
  const auto  handSpan  = r.view(r.handTree);
  if(r.pelvis>=numBones || r.upper>=numBones || r.fore>=numBones || r.hand>=numBones ||
     upperSpan.empty() || foreSpan.empty() || handSpan.empty() ||
     upperSpan.back()>=numBones || foreSpan.back()>=numBones || handSpan.back()>=numBones)
    return;
  const float w    = std::min(in.weight,1.f);
  const Vec3  grip = position(tr[r.pelvis]*in.grip);
  // the wrist so the palm is at the grip, the hand turned as the animation has it
  Vec3 fingers = r.finger<numBones ? position(tr[r.finger])-position(tr[r.hand]) : Vec3();
  if(length(fingers)<1e-3f)
    fingers = Vec3(0,-1,0);
  fingers = normalize(fingers);
  const Vec3 from = position(tr[r.hand]);
  const Vec3 to   = from + (grip-fingers*Palm - from)*w;
  // the elbow leans as the animation has it, away from the arm's middle line (not the upper arm's way: a target far
  // from the hand turns that through the shoulder-wrist line and the elbow flips)
  const Vec3 sh   = position(tr[r.upper]);
  const Vec3 bend = position(tr[r.fore]) - (sh+from)*0.5f;
  TwoBone tb;
  if(!twoBone(tr,r.upper,r.fore,r.hand,upperSpan,foreSpan,to,bend,Reach,0.f,tb))
    return;
  rotateAbout(tr,handSpan,transpose(mul(tb.r1,tb.r0)),position(tr[r.hand]));
  missNow = length(position(tr[r.hand])+fingers*Palm-grip);
  }
