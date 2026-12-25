#include "flinch.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

#include "ikmath.h"
#include "skeleton.h"
#include "skeletonprofile.h"

using namespace Tempest;
using namespace IkMath;

namespace {

constexpr float Deg        = float(M_PI)/180.f;
constexpr float TrunkFreq  = 11.f;     // rad/s: the trunk springs back...
constexpr float TrunkDamp  = 0.85f;    // ...nearly without swinging over
constexpr float NeckFreq   = 15.f;     // the head against the trunk: quicker,
constexpr float NeckDamp   = 0.5f;     // it swings
constexpr float Inertia    = 0.9f;     // the head lags behind the trunk's jerk
constexpr float BendKick   = 8.f;      // rad/s at full strength: ~16 degrees away from the blow...
constexpr float TwistKick  = 6.f;      // ...~12 about up off the middle
constexpr float HeadKick   = 7.f;      // a blow to the head throws it on top: ~22 degrees more
constexpr float MaxTrunk   = 28.f*Deg;
constexpr float MaxNeck    = 35.f*Deg;
constexpr float WaistShare = 0.4f;     // of the trunk's turn the waist does, the chest the rest
constexpr float MaxStep    = 1.f/240.f;
constexpr float RestAngle  = 0.05f*Deg;
constexpr float RestSpeed  = 0.5f*Deg;
constexpr float MaxBumpTrunk = 25.f*Deg;
constexpr float MaxBumpNeck  = 30.f*Deg;

// trunk, twist, head, freq, damp, headFreq, headDamp, floor
Flinch::BumpForm bumpForms[Flinch::Bump::KindCount] = {
  {20.f, 8.f,  22.f, 14.f, 0.75f, 18.f, 0.55f, 0.35f}, // Wall: off it, the head stays behind
  {20.f, 0.f,  -6.f, 14.f, 1.f,   16.f, 0.7f,  0.35f}, // Waist: folds over it and comes up, no swing back
  {16.f, 8.f,  18.f, 14.f, 0.75f, 18.f, 0.55f, 0.35f}, // Person: as off a wall; the other body gives
  {18.f, 0.f,  16.f, 11.f, 0.8f,  15.f, 0.5f,  0.35f}, // Pushed: the runner's way, a body at rest is softer
  {9.f,  0.f,  -8.f, 10.f, 0.9f,  12.f, 0.7f,  0.35f}, // Braced: the palms are on the wall, the chest goes on to them
                                                       // and comes back, the head with it
  {7.f,  14.f,  8.f, 18.f, 0.85f, 20.f, 0.7f,  0.35f}, // ShoulderDip (v2): compact shoulder turn on NPC brush/bump
  };

// the speed that carries a damped spring to this peak
float kickFor(float peak, float freq, float damp) {
  if(damp>=1.f)
    return peak*freq*float(M_E);
  const float w = std::sqrt(1.f-damp*damp);
  return peak*freq*std::exp(damp*std::atan2(w,damp)/w);
  }

bool enabled = []() {
  const char* v = std::getenv("OPENGOTHIC_FLINCH");
  return v==nullptr || v[0]!='0';
  }();

float yawBetween(const Vec3& a, const Vec3& b) {
  return std::atan2(dot(cross(Up,a),b), dot(a,b));
  }

// the body's frame: forward, up, side
Vec3 toBody(const Vec3& v, const Vec3& f) {
  return Vec3(dot(v,f), v.y, dot(v,cross(Up,f)));
  }

Vec3 fromBody(const Vec3& v, const Vec3& f) {
  return f*v.x + Up*v.y + cross(Up,f)*v.z;
  }

void clampLength(Vec3& v, float max) {
  const float l = length(v);
  if(l>max)
    v = v*(max/l);
  }

}

Flinch::Probe Flinch::playerProbe;
Flinch::Probe Flinch::subjectProbe;
const void*   Flinch::probeNpc = nullptr;

bool Flinch::isEnabled() {
  return enabled;
  }

void Flinch::setEnabled(bool e) {
  enabled = e;
  Log::i("flinch: ", e ? "on" : "off");
  }

struct Flinch::Rig final {
  struct Span final {
    uint32_t offset = 0;
    uint32_t count  = 0;
    };

  size_t                waist = size_t(-1), chest = size_t(-1), head = size_t(-1);
  Span                  waistTree, chestTree, headTree;
  std::vector<uint16_t> treeData;

  std::span<const uint16_t> view(Span s) const noexcept {
    return s.count == 0 ? std::span<const uint16_t>{}
                        : std::span<const uint16_t>(treeData.data() + s.offset, s.count);
    }

  size_t memoryBytes() const noexcept {
    return sizeof(*this) + treeData.capacity() * sizeof(uint16_t);
    }
  };

std::shared_ptr<const Flinch::Rig> Flinch::buildRig(const Skeleton* sk) {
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
  auto findBone = [&](BoneRole role, std::string_view fallback) {
    const size_t byRole = sk->findRole(role);
    if(byRole<nodes.size())
      return byRole;
    return fallback.empty() ? size_t(-1) : find(fallback);
    };

  size_t waist = findBone(BoneRole::Spine1, "BIP01 SPINE1");
  if(waist==size_t(-1))
    waist = findBone(BoneRole::Spine, "BIP01 SPINE");
  size_t chest = findBone(BoneRole::Chest, "BIP01 SPINE2");
  if(chest==size_t(-1))
    chest = findBone(BoneRole::UpperChest, "");
  const size_t head = findBone(BoneRole::Head, "BIP01 HEAD");
  if(head==size_t(-1) || head>=nodes.size())
    return nullptr;
  for(const size_t b : {head, waist, chest}) {
    if(b!=size_t(-1) && (b>=nodes.size() || !hasRootPath(b)))
      return nullptr;
    }
  if(waist==size_t(-1) || chest==size_t(-1) || !isUnder(chest,waist) || !isUnder(head,chest)) {
    // no trunk to bend: the head alone
    waist = size_t(-1);
    chest = size_t(-1);
    }

  size_t totalElems = 0;
  for(size_t i=0; i<nodes.size(); ++i) {
    if(isUnder(i,head))
      ++totalElems;
    if(waist!=size_t(-1) && isUnder(i,waist))
      ++totalElems;
    if(chest!=size_t(-1) && isUnder(i,chest))
      ++totalElems;
    }

  auto built = std::make_shared<Rig>();
  built->waist = waist;
  built->chest = chest;
  built->head  = head;
  built->treeData.reserve(totalElems);

  auto appendTree = [&](size_t root) -> Rig::Span {
    if(root==size_t(-1))
      return {};
    const uint32_t offset = uint32_t(built->treeData.size());
    for(size_t i=0; i<nodes.size(); ++i)
      if(isUnder(i,root))
        built->treeData.push_back(uint16_t(i));
    return {offset, uint32_t(built->treeData.size()) - offset};
    };

  if(waist!=size_t(-1)) {
    built->waistTree = appendTree(waist);
    built->chestTree = appendTree(chest);
    }
  built->headTree = appendTree(head);
  return built;
  }

std::shared_ptr<const Flinch::Rig> Flinch::cachedRig(const Skeleton* sk) {
  if(sk==nullptr)
    return nullptr;
  return sk->flinchRigCache().getOrBuild<Rig>([sk](size_t& outBytes) {
    auto built = buildRig(sk);
    outBytes = built ? built->memoryBytes() : 0;
    return built;
    });
  }

bool Flinch::isValidFor(const Skeleton* sk) {
  return cachedRig(sk)!=nullptr;
  }

void Flinch::probeDefault(const Skeleton* sk, Probe& p) {
  Flinch def;
  def.rig = cachedRig(sk);
  def.probe(p);
  }

void Flinch::setSkeleton(const Skeleton* sk) {
  *this = Flinch();
  rig = cachedRig(sk);
  }

bool Flinch::active() const {
  return trunk!=Vec3() || trunkV!=Vec3() || neck!=Vec3() || neckV!=Vec3() || bumpActive();
  }

bool Flinch::bumpActive() const {
  return bTrunk!=Vec3() || bTrunkV!=Vec3() || bNeck!=Vec3() || bNeckV!=Vec3();
  }

Flinch::BumpForm& Flinch::bumpForm(Bump::Kind kind) {
  return bumpForms[kind<Bump::KindCount ? kind : Bump::Wall];
  }

void Flinch::bump(const Bump& b, const Vec3& fwd) {
  if(rig==nullptr || b.kind>=Bump::KindCount)
    return;
  const Vec3 f = normalize(Vec3(fwd.x,0,fwd.z));
  if(length(f)>0.5f)
    forward = f;
  const Vec3 n = normalize(Vec3(b.normal.x,0,b.normal.z));
  const float s = std::clamp(b.strength,0.f,1.f);
  if(length(n)<0.5f || s<=0.f)
    return;
  const auto& form = bumpForms[b.kind];
  const float a    = form.floor + (1.f-form.floor)*s;
  bFreq     = std::max(form.freq,1.f);
  bDamp     = std::clamp(form.damp,0.1f,1.f);
  bHeadFreq = std::max(form.headFreq,1.f);
  bHeadDamp = std::clamp(form.headDamp,0.1f,1.f);

  // where the top of the trunk is thrown, and where the obstacle is
  const Vec3 thrown   = (b.kind==Bump::Waist || b.kind==Bump::Braced) ? n*-1.f : n;
  const Vec3 obstacle = b.kind==Bump::Pushed ? Vec3() : n*-1.f;
  const Vec3 axis     = toBody(cross(Up,thrown),forward);
  bTrunkV += axis*(kickFor(form.trunk*Deg,bFreq,bDamp)*a);
  // the shoulder that meets the obstacle stops, the other one goes on: the trunk turns to the obstacle
  float side = toBody(obstacle,forward).z;
  if(b.kind==Bump::ShoulderDip && std::abs(side)<0.35f)
    side = side>=0.f ? 0.55f : -0.55f;
  bTrunkV += Vec3(0,1,0)*(-kickFor(form.twist*Deg,bFreq,bDamp)*a*std::clamp(side,-1.f,1.f));
  bNeckV  += axis*(-kickFor(form.head*Deg,bHeadFreq,bHeadDamp)*a);
  bumps++;
  }

void Flinch::hit(const Hit& h, const Vec3& fwd) {
  if(rig==nullptr || !enabled)
    return;
  const Vec3 f = normalize(Vec3(fwd.x,0,fwd.z));
  if(length(f)>0.5f)
    forward = f;

  // straight down or up: it pushes the body back
  Vec3 d = normalize(Vec3(h.dir.x,0,h.dir.z));
  if(length(d)<0.5f)
    d = forward*-1.f;
  const float s  = std::clamp(h.strength,0.f,1.f);
  const float ht = std::clamp(h.height,0.f,1.f);

  // the top of the trunk goes where the blow pushes: about cross(up, d); higher has more lever
  const Vec3 axis = toBody(cross(Up,d),forward);
  trunkV += axis*(BendKick*s*(0.6f + 0.4f*ht));
  trunkV += Vec3(0,1,0)*(TwistKick*s*std::clamp(h.twist,-1.f,1.f));
  neckV  += axis*(HeadKick*s*std::clamp((ht-0.75f)/0.25f,0.f,1.f));

  hits++;
  lastStrength = s;
  lastHeight   = ht;
  }

bool Flinch::update(const Input& in) {
  if(rig==nullptr)
    return false;
  const Vec3 f = normalize(Vec3(in.forward.x,0,in.forward.z));
  if(length(f)>0.5f)
    forward = f;
  headOnly = in.headOnly || rig->waist==size_t(-1);
  if(!active())
    return false;
  if(!enabled) {
    trunk = trunkV = neck = neckV = Vec3();
    if(!bumpActive())
      return true;
    }

  const float dt = float(in.dt)/1000.f;
  if(dt<=0.f)
    return false;
  const int   n = std::max(1,int(std::ceil(dt/MaxStep)));
  const float h = dt/float(n);
  for(int i=0; i<n; ++i) {
    // a damped spring each; the head is shaken by how the trunk speeds up
    const Vec3 at = trunk*(-TrunkFreq*TrunkFreq) - trunkV*(2.f*TrunkDamp*TrunkFreq);
    trunkV += at*h;
    trunk  += trunkV*h;
    const Vec3 an = neck*(-NeckFreq*NeckFreq) - neckV*(2.f*NeckDamp*NeckFreq) - at*Inertia;
    neckV  += an*h;
    neck   += neckV*h;
    // the bump: the same springs with its own stiffness, the head is thrown by itself
    bTrunkV += (bTrunk*(-bFreq*bFreq) - bTrunkV*(2.f*bDamp*bFreq))*h;
    bTrunk  += bTrunkV*h;
    bNeckV  += (bNeck*(-bHeadFreq*bHeadFreq) - bNeckV*(2.f*bHeadDamp*bHeadFreq))*h;
    bNeck   += bNeckV*h;
    }
  clampLength(trunk,MaxTrunk);
  clampLength(neck, MaxNeck);
  clampLength(bTrunk,MaxBumpTrunk);
  clampLength(bNeck, MaxBumpNeck);
  if(length(bTrunk)<RestAngle && length(bTrunkV)<RestSpeed && length(bNeck)<RestAngle && length(bNeckV)<RestSpeed)
    bTrunk = bTrunkV = bNeck = bNeckV = Vec3();

  if(length(trunk)<RestAngle && length(trunkV)<RestSpeed && length(neck)<RestAngle && length(neckV)<RestSpeed)
    trunk = trunkV = neck = neckV = Vec3();
  return true;
  }

void Flinch::apply(Matrix4x4* tr, size_t numBones) {
  if(rig==nullptr || !active())
    return;
  const auto& r         = *rig;
  const auto  headSpan  = r.view(r.headTree);
  const auto  chestSpan = r.view(r.chestTree);
  const auto  waistSpan = r.view(r.waistTree);
  if(r.head>=numBones || headSpan.empty() || headSpan.back()>=numBones)
    return;
  const Vec3  t  = fromBody(trunk+bTrunk,forward);
  const float at = length(t);
  Vec3 n = fromBody(neck+bNeck,forward);
  if(!headOnly && !chestSpan.empty() && !waistSpan.empty() &&
     chestSpan.back()<numBones && waistSpan.back()<numBones &&
     r.waist<numBones && r.chest<numBones) {
    if(at>0.f) {
      const Vec3 axis = t*(1.f/at);
      rotateAbout(tr,waistSpan,axisAngle(axis,at*WaistShare),       position(tr[r.waist]));
      rotateAbout(tr,chestSpan,axisAngle(axis,at*(1.f-WaistShare)), position(tr[r.chest]));
      }
    } else {
    // four legs: the trunk carries the front paws on the ground, the head takes all of it
    n += t;
    }
  const float an = length(n);
  if(an>0.f)
    rotateAbout(tr,headSpan,axisAngle(n*(1.f/an),an),position(tr[r.head]));
  }

void Flinch::probe(Probe& p) const {
  if(rig==nullptr) {
    p = Probe();
    return;
    }
  p.valid    = true;
  p.active   = active();
  // the bend: the trunk's turn without the part about up
  const Vec3 bendB = Vec3(trunk.x,0,trunk.z);
  p.bend     = length(bendB)/Deg;
  const Vec3 top = cross(fromBody(bendB,forward),Up); // where the top of the trunk goes
  p.bendYaw  = length(top)>1e-5f ? yawBetween(forward,normalize(top))/Deg : 0.f;
  p.twist    = trunk.y/Deg;
  p.head     = length(neck)/Deg;
  p.hits     = hits;
  p.strength = lastStrength;
  p.height   = lastHeight;
  // a turn about the side axis leans forward
  p.bumpPitch = bTrunk.z/Deg;
  p.bumpRoll  = bTrunk.x/Deg;
  p.bumpTwist = bTrunk.y/Deg;
  p.bumpHead  = bNeck.z/Deg;
  p.bumps     = bumps;
  }
