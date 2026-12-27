#include "hitzones.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>

#include "ikmath.h"
#include "skeleton.h"

using namespace Tempest;
using namespace IkMath;

namespace {

constexpr float RefSize   = 160.f; // cm: a human from the toes to the head bone; the radii below are for it
constexpr float FitPart   = 0.8f;  // the thickness takes in that much of the flesh around a bone (the
constexpr float FitHead   = 0.9f;  // head more: a snout, the back of the skull is the head too)...
constexpr size_t FitMin   = 3;     // ...if it has that many points
constexpr float FitMax    = 0.35f; // of the creature's size at most

bool fitEnabled = true;

struct Kind final {
  HitZones::Zone zone;
  float          r;     // cm, for RefSize
  };

struct BaseEnd final {
  uint32_t      bone = 0;
  Tempest::Vec3 at   = {};
  };

struct BaseCapsule final {
  BaseEnd        a, b;
  float          guess = 0.f;
  HitZones::Zone zone  = HitZones::None;
  uint32_t       owner = uint32_t(-1);
  };

bool has(std::string_view name, std::string_view part) {
  return name.find(part)!=std::string_view::npos;
  }

bool hasUpper(std::string_view raw, std::string_view upperNeedle) {
  if(upperNeedle.empty())
    return true;
  if(raw.size()<upperNeedle.size())
    return false;
  for(size_t i=0; i+upperNeedle.size()<=raw.size(); ++i) {
    bool match = true;
    for(size_t j=0; j<upperNeedle.size(); ++j) {
      const char c = char(std::toupper(static_cast<unsigned char>(raw[i+j])));
      if(c!=upperNeedle[j]) {
        match = false;
        break;
        }
      }
    if(match)
      return true;
    }
  return false;
  }

bool isSlot(std::string_view name) {
  return name.substr(0,3)=="ZS_";
  }

Kind kindOf(std::string_view raw) {
  if(hasUpper(raw,"HEAD"))
    return {HitZones::Head,11};
  if(hasUpper(raw,"KIEFER") || hasUpper(raw,"JAW"))
    return {HitZones::Head,8};
  if(hasUpper(raw,"NECK"))
    return {HitZones::Body,7};
  if(hasUpper(raw,"CLAVICLE") || hasUpper(raw,"SHOULDER"))
    return {HitZones::Body,8};
  if(hasUpper(raw,"UPPERARM"))
    return {HitZones::Limb,6};
  if(hasUpper(raw,"FOREARM") || hasUpper(raw,"LOWERARM"))
    return {HitZones::Limb,5};
  if(hasUpper(raw,"FINGER") || hasUpper(raw,"INDEX") || hasUpper(raw,"THUMB"))
    return {HitZones::Limb,3};
  if(hasUpper(raw,"HAND"))
    return {HitZones::Limb,4};
  if(hasUpper(raw,"THIGH") || hasUpper(raw,"UPLEG") || hasUpper(raw,"UPPERLEG"))
    return {HitZones::Limb,8};
  if(hasUpper(raw,"CALF") || hasUpper(raw,"SHIN") || hasUpper(raw,"LOWERLEG"))
    return {HitZones::Limb,6};
  if(hasUpper(raw,"TOE") || hasUpper(raw,"BALL"))
    return {HitZones::Limb,4};
  if(hasUpper(raw,"FOOT") || hasUpper(raw,"PAW"))
    return {HitZones::Limb,5};
  if(hasUpper(raw,"TAIL"))
    return {HitZones::Limb,5};
  if(hasUpper(raw,"LEG") || hasUpper(raw,"ARM") || hasUpper(raw,"CLAW") || hasUpper(raw,"ZANGE") ||
     hasUpper(raw,"PINCER") || hasUpper(raw,"FUEHLER") || hasUpper(raw,"WING"))
    return {HitZones::Limb,4};
  if(hasUpper(raw,"PELVIS") || hasUpper(raw,"HIPS"))
    return {HitZones::Body,14};
  if(hasUpper(raw,"SPINE") || hasUpper(raw,"CHEST"))
    return {HitZones::Body,15};
  return {HitZones::Body,12};
  }

size_t unpackOwner(uint32_t owner) noexcept {
  return owner==uint32_t(-1) ? size_t(-1) : size_t(owner);
  }

Vec3 evalPoint(const Matrix4x4* tr, size_t bone, const Vec3& at) {
  const float* m = tr[bone].data();
  const float  x = at.x, y = at.y, z = at.z;
  if(x==0.f && y==0.f && z==0.f)
    return Vec3(m[12],m[13],m[14]);
  const float w  = m[3]*x + m[7]*y + m[11]*z + m[15];
  const float rx = m[0]*x + m[4]*y + m[8]*z  + m[12];
  const float ry = m[1]*x + m[5]*y + m[9]*z  + m[13];
  const float rz = m[2]*x + m[6]*y + m[10]*z + m[14];
  if(w==1.f)
    return Vec3(rx,ry,rz);
  return Vec3(rx/w,ry/w,rz/w);
  }

Vec3 evalPoint(const Matrix4x4* tr, const BaseEnd& e) {
  return evalPoint(tr,size_t(e.bone),e.at);
  }

float segmentDist(const Vec3& p, const Vec3& a, const Vec3& b) {
  const Vec3  ab = b-a;
  const float l  = dot(ab,ab);
  const float t  = l>1e-6f ? std::clamp(dot(p-a,ab)/l,0.f,1.f) : 0.f;
  return length(a+ab*t-p);
  }

// a ray (rd: unit) and a sphere: the distance it enters at, 0 from inside, -1: misses
float sphereHit(const Vec3& ro, const Vec3& rd, const Vec3& c, float r) {
  const Vec3  oc = ro - c;
  const float b  = dot(oc,rd);
  const float cc = dot(oc,oc) - r*r;
  if(cc<=0.f)
    return 0.f;
  const float h = b*b - cc;
  if(h<0.f)
    return -1.f;
  const float t = -b - std::sqrt(h);
  return t>=0.f ? t : -1.f;
  }

// a ray and a capsule from pa to pb
float capsuleHit(const Vec3& ro, const Vec3& rd, const Vec3& pa, const Vec3& pb, float r) {
  const Vec3  ba   = pb - pa;
  const float baba = dot(ba,ba);
  float       best = -1.f;
  auto take = [&](float t) {
    if(t>=0.f && (best<0.f || t<best))
      best = t;
    };
  if(baba>1e-4f) {
    const Vec3  oa   = ro - pa;
    const float k    = std::clamp(dot(oa,ba)/baba,0.f,1.f);
    if(length(oa - ba*k)<=r)
      return 0.f;
    const float bard = dot(ba,rd);
    const float baoa = dot(ba,oa);
    const float a    = baba - bard*bard;
    if(a>1e-6f) {
      const float b = baba*dot(rd,oa) - baoa*bard;
      const float c = baba*dot(oa,oa) - baoa*baoa - r*r*baba;
      const float h = b*b - a*c;
      if(h<0.f)
        return -1.f; // misses the endless cylinder: the caps lie inside it
      const float t = (-b - std::sqrt(h))/a;
      const float y = baoa + t*bard;
      if(y>0.f && y<baba)
        take(t);
      }
    take(sphereHit(ro,rd,pb,r));
    }
  take(sphereHit(ro,rd,pa,r));
  return best;
  }

}

struct HitZones::BaseModel final {
  std::vector<BaseCapsule> caps;
  size_t                   numNodes = 0;
  float                    size     = 0.f; // cm: the creature from end to end (the bind pose)

  size_t memoryBytes() const noexcept {
    return sizeof(*this) + caps.capacity() * sizeof(BaseCapsule);
    }
  };

struct HitZones::FittedRadii final {
  std::vector<float>   r;
  std::vector<uint8_t> fitted;

  size_t memoryBytes() const noexcept {
    return sizeof(*this) + r.capacity() * sizeof(float) + fitted.capacity() * sizeof(uint8_t);
    }
  };

std::shared_ptr<const HitZones::BaseModel> HitZones::buildBaseModel(const Skeleton* sk, size_t& bytes) {
  bytes = 0;
  if(sk==nullptr || sk->tr.size()!=sk->nodes.size() || sk->nodes.size()>std::numeric_limits<uint32_t>::max())
    return nullptr;

  auto& nodes = sk->nodes;
  auto  skip  = [&](size_t i) {
    return nodes[i].parent==size_t(-1) || isSlot(nodes[i].name) || has(nodes[i].name,"FOOTSTEPS");
    };
  auto  pos   = [&](size_t i) {
    return position(sk->tr[i]);
    };
  // a point (in the model) in the frame of a bone
  auto  local = [&](size_t bone, const Vec3& p) {
    Matrix4x4 inv = sk->tr[bone];
    inv.inverse();
    Vec3 at = p;
    inv.project(at);
    return BaseEnd{uint32_t(bone),at};
    };

  // how big the creature is: the radii are for a human
  Vec3 lo = {}, hi = {};
  bool any = false;
  for(size_t i=0; i<nodes.size(); ++i) {
    if(skip(i))
      continue;
    const Vec3 p = pos(i);
    lo  = any ? Vec3(std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)) : p;
    hi  = any ? Vec3(std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)) : p;
    any = true;
    }
  if(!any)
    return nullptr;
  const float k = std::max({hi.x-lo.x,hi.y-lo.y,hi.z-lo.z})/RefSize;
  if(k<=0.01f)
    return nullptr;

  std::vector<BaseCapsule> caps;
  for(size_t i=0; i<nodes.size(); ++i) {
    if(skip(i))
      continue;
    const Kind ki = kindOf(nodes[i].name);
    const Vec3 pi = pos(i);

    // from the parent to the bone: the parent's zone and thickness
    const size_t p = nodes[i].parent;
    if(p<nodes.size() && !skip(p)) {
      const Kind kp = kindOf(nodes[p].name);
      const Vec3 pp = pos(p);
      BaseCapsule c;
      c.a     = BaseEnd{uint32_t(p),Vec3()};
      c.b     = BaseEnd{uint32_t(i),Vec3()};
      c.guess = kp.r*k;
      c.zone  = kp.zone;
      c.owner = uint32_t(p);
      // the trunk ends where the neck, the head begin: else its round end covers the chin
      const float len = length(pi-pp);
      if(kp.zone==HitZones::Body && (ki.zone==HitZones::Head || has(nodes[i].name,"NECK")) && len>0.f)
        c.b = local(i, pi - (pi-pp)*(std::min(c.guess,len)/len));
      caps.push_back(c);
      }

    bool   children   = false;
    size_t helmetBone = size_t(-1);
    for(size_t j=0; j<nodes.size(); ++j) {
      if(nodes[j].parent!=i)
        continue;
      if(!skip(j))
        children = true;
      else if(nodes[j].name=="ZS_HELMET")
        helmetBone = j;
      }

    if(ki.zone==HitZones::Head && has(nodes[i].name,"HEAD")) {
      // the skull: up to the helmet slot (a human), else on past the bone, away from the neck
      BaseCapsule c;
      c.a     = BaseEnd{uint32_t(i),Vec3()};
      c.guess = ki.r*k;
      c.zone  = HitZones::Head;
      c.owner = uint32_t(i);
      if(helmetBone!=size_t(-1)) {
        // in the head's frame: the head's mesh goes with the head, the slot does not quite
        c.b = local(i, pos(helmetBone));
        } else {
        Vec3 dir = p<nodes.size() ? normalize(pi-pos(p)) : Vec3(0,1,0);
        if(length(dir)<0.5f)
          dir = Vec3(0,1,0);
        c.b = local(i, pi + dir*(c.guess*1.2f));
        }
      caps.push_back(c);
      }
    else if(!children) {
      // an end: a hand, a toe, a tail tip
      BaseCapsule c;
      c.a     = BaseEnd{uint32_t(i),Vec3()};
      c.b     = c.a;
      c.guess = ki.r*k;
      c.zone  = ki.zone;
      c.owner = uint32_t(i);
      caps.push_back(c);
      }
    }
  if(caps.empty())
    return nullptr;

  auto model = std::make_shared<HitZones::BaseModel>();
  model->caps     = std::move(caps);
  model->numNodes = nodes.size();
  model->size     = k*RefSize;
  bytes           = model->memoryBytes();
  return model;
  }

std::shared_ptr<const HitZones::FittedRadii> HitZones::buildFitImpl(const BaseModel& base,
                                                                    const Skeleton& sk,
                                                                    const std::vector<Shape>& sh,
                                                                    size_t& bytes) {
  bytes = 0;
  const size_t numNodes = base.numNodes;
  size_t totalPoints = 0;
  for(const auto& s : sh) {
    if(s.byNode!=nullptr)
      for(size_t n=0; n<s.byNode->size() && n<numNodes; ++n)
        totalPoints += (*s.byNode)[n].size();
    if(s.points!=nullptr && s.node<numNodes)
      totalPoints += s.points->size();
    }
  if(totalPoints<FitMin)
    return nullptr;

  const auto&  bind    = sk.tr;
  const size_t numCaps = base.caps.size();
  std::vector<Vec3> pa(numCaps), pb(numCaps);
  for(size_t i=0; i<numCaps; ++i) {
    pa[i] = evalPoint(bind.data(),base.caps[i].a);
    pb[i] = evalPoint(bind.data(),base.caps[i].b);
    }

  // each point to the nearest capsule of its bone (else of any: the flesh of a bone without one), in the
  // bind pose; the thickness takes in most of each one's points
  std::vector<std::vector<float>> dist(numCaps);
  auto processPoint = [&](size_t node, Vec3 q) {
    bind[node].project(q);
    size_t best = size_t(-1);
    float  bd   = 0;
    for(int pass=0; pass<2 && best==size_t(-1); ++pass)
      for(size_t i=0; i<numCaps; ++i) {
        const auto& c = base.caps[i];
        if(pass==0 && unpackOwner(c.owner)!=node)
          continue;
        const float d = segmentDist(q,pa[i],pb[i]);
        if(best==size_t(-1) || d<bd) {
          best = i;
          bd   = d;
          }
        }
    if(best!=size_t(-1))
      dist[best].push_back(bd);
    };

  for(const auto& s : sh) {
    if(s.byNode!=nullptr)
      for(size_t n=0; n<s.byNode->size() && n<numNodes; ++n)
        for(const auto& p : (*s.byNode)[n])
          processPoint(n,p);
    if(s.points!=nullptr && s.node<numNodes)
      for(const auto& p : *s.points)
        processPoint(s.node,p);
    }

  bool anyFitted = false;
  for(size_t i=0; i<numCaps; ++i) {
    if(dist[i].size()>=FitMin) {
      anyFitted = true;
      break;
      }
    }
  if(!anyFitted)
    return nullptr;

  auto out = std::make_shared<HitZones::FittedRadii>();
  out->r.resize(numCaps);
  out->fitted.assign(numCaps,0);
  for(size_t i=0; i<numCaps; ++i) {
    auto& d = dist[i];
    if(d.size()<FitMin) {
      out->r[i] = base.caps[i].guess;
      continue;
      }
    std::sort(d.begin(),d.end());
    const float part = base.caps[i].zone==HitZones::Head ? FitHead : FitPart;
    const float r    = d[std::min(d.size()-1,size_t(float(d.size())*part))];
    out->r[i]        = std::clamp(r,0.5f,base.size*FitMax);
    out->fitted[i]   = 1;
    }
  bytes = out->memoryBytes();
  return out;
  }

HitZones::HitZones() = default;
HitZones::~HitZones() = default;
HitZones::HitZones(const HitZones&) = default;
HitZones& HitZones::operator=(const HitZones&) = default;

HitZones::HitZones(HitZones&& other) noexcept
  : base(std::move(other.base)),
    fitted(std::move(other.fitted)),
    skeleton(other.skeleton),
    rev(other.rev) {
  other.skeleton = nullptr;
  other.rev      = 0;
  }

HitZones& HitZones::operator=(HitZones&& other) noexcept {
  if(this!=&other) {
    base           = std::move(other.base);
    fitted         = std::move(other.fitted);
    skeleton       = other.skeleton;
    rev            = other.rev;
    other.skeleton = nullptr;
    other.rev      = 0;
    }
  return *this;
  }

bool HitZones::isFitEnabled() {
  return fitEnabled;
  }

void HitZones::setFitEnabled(bool e) {
  fitEnabled = e;
  }

bool HitZones::isValid() const noexcept {
  return base!=nullptr && !base->caps.empty();
  }

float HitZones::radiusAt(size_t i) const noexcept {
  if(fitted!=nullptr && i<fitted->r.size())
    return fitted->r[i];
  return base->caps[i].guess;
  }

bool HitZones::isFittedAt(size_t i) const noexcept {
  return fitted!=nullptr && i<fitted->fitted.size() && fitted->fitted[i]!=0;
  }

size_t HitZones::capsuleCount() const noexcept {
  return base!=nullptr ? base->caps.size() : 0;
  }

HitZones::Capsule HitZones::capsuleAt(size_t i) const noexcept {
  Capsule out;
  if(base==nullptr || i>=base->caps.size())
    return out;
  const auto& c = base->caps[i];
  out.a      = End{size_t(c.a.bone),c.a.at};
  out.b      = End{size_t(c.b.bone),c.b.at};
  out.r      = radiusAt(i);
  out.guess  = c.guess;
  out.zone   = c.zone;
  out.owner  = unpackOwner(c.owner);
  out.fitted = isFittedAt(i);
  return out;
  }

float HitZones::creatureSize() const noexcept {
  return base!=nullptr ? base->size : 0.f;
  }

void HitZones::setSkeleton(const Skeleton* sk) {
  ++rev;
  base.reset();
  fitted.reset();
  skeleton = sk;
  if(sk==nullptr || sk->tr.size()!=sk->nodes.size() || sk->nodes.size()>std::numeric_limits<uint32_t>::max())
    return;
  base = sk->hitZonesCache().getOrBuild<BaseModel>([sk](size_t& bytes) {
    return buildBaseModel(sk,bytes);
    });
  }

void HitZones::fit(const std::vector<Shape>& sh) {
  ++rev;
  fitted.reset();
  if(!fitEnabled || base==nullptr || skeleton==nullptr || skeleton->tr.size()!=base->numNodes)
    return;
  size_t bytes = 0;
  fitted = buildFitImpl(*base,*skeleton,sh,bytes);
  }

std::shared_ptr<const HitZones::FittedRadii> HitZones::buildFit(const std::vector<Shape>& sh, size_t& bytes) const {
  bytes = 0;
  if(!fitEnabled || base==nullptr || skeleton==nullptr || skeleton->tr.size()!=base->numNodes)
    return nullptr;
  return buildFitImpl(*base,*skeleton,sh,bytes);
  }

void HitZones::applyFit(std::shared_ptr<const FittedRadii> f) noexcept {
  ++rev;
  if(f!=nullptr && base!=nullptr && f->r.size()==base->caps.size() && f->fitted.size()==base->caps.size())
    fitted = std::move(f);
  else
    fitted.reset();
  }

void HitZones::clearFit() noexcept {
  ++rev;
  fitted.reset();
  }

Vec3 HitZones::point(const Matrix4x4* tr, const End& e) {
  return evalPoint(tr,e.bone,e.at);
  }

HitZones::Zone HitZones::rayTest(const Matrix4x4* tr, size_t numBones, float scale, const Vec3& from, const Vec3& to, float& t, size_t* bone) const {
  t = 0;
  if(bone!=nullptr)
    *bone = size_t(-1);
  const Vec3  d   = to - from;
  const float len = length(d);
  if(tr==nullptr || len<1e-3f)
    return None;
  const Vec3 rd   = d*(1.f/len);
  float      best = len;
  Zone       ret  = None;
  if(base!=nullptr) {
    for(size_t i=0; i<base->caps.size(); ++i) {
      const auto& c = base->caps[i];
      if(c.a.bone>=numBones || c.b.bone>=numBones)
        continue;
      const float h = capsuleHit(from,rd,evalPoint(tr,c.a),evalPoint(tr,c.b),radiusAt(i)*scale);
      if(h>=0.f && h<best) {
        best = h;
        ret  = c.zone;
        if(bone!=nullptr)
          *bone = unpackOwner(c.owner);
        }
      }
    }
  t = best;
  return ret;
  }

size_t HitZones::closestBone(const Matrix4x4* tr, size_t numBones, float scale, const Vec3& at) const {
  if(tr==nullptr || !isValid())
    return size_t(-1);
  float  best = std::numeric_limits<float>::infinity();
  size_t bone = size_t(-1);
  for(size_t i=0; i<base->caps.size(); ++i) {
    const auto&  c     = base->caps[i];
    const size_t owner = unpackOwner(c.owner);
    if(c.a.bone>=numBones || c.b.bone>=numBones || owner>=numBones)
      continue;
    const auto  a = evalPoint(tr,c.a), b = evalPoint(tr,c.b), ab = b-a;
    const float length2  = ab.quadLength();
    const float t        = length2>1.e-6f ? std::clamp(Vec3::dotProduct(at-a,ab)/length2,0.f,1.f) : 0.f;
    const float distance = std::abs((at-(a+ab*t)).length()-radiusAt(i)*scale);
    if(distance<best) {
      best = distance;
      bone = owner;
      }
    }
  return bone;
  }

bool HitZones::center(const Matrix4x4* tr, size_t numBones, Zone z, Vec3& at) const {
  if(tr==nullptr || !isValid())
    return false;
  // the head, the trunk: the middle of their capsules; a limb: the biggest one (a thigh)
  Vec3  sum  = {};
  float wsum = 0, wmax = 0;
  for(size_t i=0; i<base->caps.size(); ++i) {
    const auto& c = base->caps[i];
    if(c.zone!=z || c.a.bone>=numBones || c.b.bone>=numBones)
      continue;
    const Vec3  pa = evalPoint(tr,c.a), pb = evalPoint(tr,c.b);
    const float r  = radiusAt(i);
    const float w  = (length(pb-pa) + 2.f*r)*r*r;
    if(z==Limb) {
      if(w>wmax) {
        wmax = w;
        at   = (pa+pb)*0.5f;
        }
      continue;
      }
    sum  += (pa+pb)*(0.5f*w);
    wsum += w;
    }
  if(z==Limb)
    return wmax>0.f;
  if(wsum<=0.f)
    return false;
  at = sum*(1.f/wsum);
  return true;
  }

void HitZones::posed(const Matrix4x4* tr, size_t numBones, float scale, std::vector<Posed>& out) const {
  out.clear();
  if(tr==nullptr || !isValid())
    return;
  out.reserve(base->caps.size());
  for(size_t i=0; i<base->caps.size(); ++i) {
    const auto& c = base->caps[i];
    if(c.a.bone>=numBones || c.b.bone>=numBones)
      continue;
    out.push_back({evalPoint(tr,c.a),evalPoint(tr,c.b),radiusAt(i)*scale,c.zone,unpackOwner(c.owner)});
    }
  }

float HitZones::horizontalBodyGap(const std::vector<Posed>& first, const std::vector<Posed>& second,
                                 const Vec3& offset) {
  float gap = std::numeric_limits<float>::infinity();
  for(const auto& firstCapsule:first) {
    if(firstCapsule.zone!=Body)
      continue;
    const Vec3 a(firstCapsule.a.x+offset.x,0,firstCapsule.a.z+offset.z);
    const Vec3 u(firstCapsule.b.x-firstCapsule.a.x,0,firstCapsule.b.z-firstCapsule.a.z);
    const float aa = dot(u,u);
    for(const auto& secondCapsule:second) {
      if(secondCapsule.zone!=Body)
        continue;
      const Vec3 b(secondCapsule.a.x,0,secondCapsule.a.z);
      const Vec3 v(secondCapsule.b.x-secondCapsule.a.x,0,secondCapsule.b.z-secondCapsule.a.z);
      const Vec3 r = a-b;
      const float ee = dot(v,v), f = dot(v,r);
      float s = 0, t = 0;
      if(aa<=1.e-6f)
        t = ee>1.e-6f ? std::clamp(f/ee,0.f,1.f) : 0.f;
      else {
        const float c = dot(u,r);
        if(ee<=1.e-6f)
          s = std::clamp(-c/aa,0.f,1.f);
        else {
          const float bb = dot(u,v), denominator = aa*ee-bb*bb;
          if(denominator>1.e-6f)
            s = std::clamp((bb*f-c*ee)/denominator,0.f,1.f);
          t = (bb*s+f)/ee;
          if(t<0) { t = 0; s = std::clamp(-c/aa,0.f,1.f); }
          else if(t>1) { t = 1; s = std::clamp((bb-c)/aa,0.f,1.f); }
          }
        }
      gap = std::min(gap,length(r+u*s-v*t)-firstCapsule.r-secondCapsule.r);
      }
    }
  return gap;
  }

std::string HitZones::dump(const Matrix4x4* tr, size_t numBones, float scale) const {
  std::string out;
  if(tr==nullptr || !isValid())
    return out;
  for(size_t i=0; i<base->caps.size(); ++i) {
    const auto& c = base->caps[i];
    if(c.a.bone>=numBones || c.b.bone>=numBones)
      continue;
    const Vec3 a = evalPoint(tr,c.a), b = evalPoint(tr,c.b);
    const float r = radiusAt(i);
    char buf[200];
    std::snprintf(buf,sizeof(buf),"  %s %zu-%zu: %.0f %.0f %.0f - %.0f %.0f %.0f r %.1f (guess %.1f)\n",
                  std::string(name(c.zone)).c_str(),size_t(c.a.bone),size_t(c.b.bone),
                  double(a.x),double(a.y),double(a.z),double(b.x),double(b.y),double(b.z),
                  double(r*scale),double(c.guess*scale));
    out += buf;
    }
  return out;
  }

std::string HitZones::coverage(const Matrix4x4* tr, size_t numBones, float scale) const {
  return coverage(tr,numBones,scale,{});
  }

std::string HitZones::coverage(const Matrix4x4* tr, size_t numBones, float scale, const std::vector<Shape>& shape) const {
  // each point of the body as posed: the zone of the capsule nearest to it among its bone's (the flesh of
  // that zone), whether it is in a capsule of that zone, in one of another zone only, in none
  struct Count { size_t n = 0, own = 0, wrong = 0; };
  Count cnt[4];
  if(tr!=nullptr && isValid()) {
    const size_t limit = std::min(numBones,base->numNodes);
    auto processPoint = [&](size_t node, Vec3 q) {
      tr[node].project(q);
      Zone  zone = None, any = None;
      float bd   = 0;
      bool  in   = false;
      for(size_t i=0; i<base->caps.size(); ++i) {
        const auto& c = base->caps[i];
        if(c.a.bone>=numBones || c.b.bone>=numBones)
          continue;
        const float d = segmentDist(q,evalPoint(tr,c.a),evalPoint(tr,c.b));
        if(unpackOwner(c.owner)==node && (zone==None || d<bd)) {
          zone = c.zone;
          bd   = d;
          }
        if(d<=radiusAt(i)*scale)
          any = any==None ? c.zone : any;
        }
      if(zone==None)
        return;
      for(size_t i=0; i<base->caps.size(); ++i) {
        const auto& c = base->caps[i];
        if(c.zone==zone && c.a.bone<numBones && c.b.bone<numBones &&
           segmentDist(q,evalPoint(tr,c.a),evalPoint(tr,c.b))<=radiusAt(i)*scale)
          in = true;
        }
      auto& k = cnt[zone];
      ++k.n;
      if(in)
        ++k.own;
      else if(any!=None)
        ++k.wrong;
      };
    for(const auto& s : shape) {
      if(s.byNode!=nullptr)
        for(size_t n=0; n<s.byNode->size() && n<limit; ++n)
          for(const auto& p : (*s.byNode)[n])
            processPoint(n,p);
      if(s.points!=nullptr && s.node<limit)
        for(const auto& p : *s.points)
          processPoint(s.node,p);
      }
    }
  std::string out = "  coverage (points in their zone / in another / in none):";
  for(Zone z:{Head,Body,Limb}) {
    auto& k = cnt[z];
    if(k.n==0)
      continue;
    char buf[96];
    std::snprintf(buf,sizeof(buf)," %s %zu: %.0f%% / %.0f%% / %.0f%%;",std::string(name(z)).c_str(),k.n,
                  100.0*double(k.own)/double(k.n),100.0*double(k.wrong)/double(k.n),100.0*double(k.n-k.own-k.wrong)/double(k.n));
    out += buf;
    }
  size_t fittedCount = 0;
  const size_t totalCaps = base!=nullptr ? base->caps.size() : 0;
  for(size_t i=0; i<totalCaps; ++i)
    if(isFittedAt(i))
      ++fittedCount;
  char buf[96];
  std::snprintf(buf,sizeof(buf)," %zu of %zu capsules fitted (%s)",fittedCount,totalCaps,fitEnabled ? "fit on" : "fit off");
  return out + buf;
  }

std::string_view HitZones::name(Zone z) {
  switch(z) {
    case None: return "none";
    case Body: return "body";
    case Head: return "head";
    case Limb: return "limb";
    }
  return "?";
  }
