#include "animblend.h"

#include "animmath.h"
#include "animsample.h"
#include "savearchive.h"

#include <Tempest/Log>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

using namespace Tempest;

namespace {

using Quat = asset::Quat;

constexpr uint64_t MaxGap   = 250;     // ms between two frames: longer, and the velocity is not known
constexpr float    MaxSpeed = 3000.f;  // cm/s of a bone in its parent
constexpr float    MaxTurn  = 40.f;    // rad/s
constexpr float    MinAngle = 1e-4f;   // radians: less is no offset
constexpr float    MinMove  = 0.01f;   // cm
constexpr float    MaxTurnOffset = 170.f*float(M_PI)/180.f; // going further out, a rotation would flip the short way round
constexpr float    OutPerSpeed   = 0.135f; // how much further out (of the offset) the curve goes per unit of outSpeed
constexpr float    SidePeak      = 0.197f; // the curve from zero goes aside up to this * v0 * t1

bool enabled = []() {
  const char* v = std::getenv("JIVAT_ANIBLEND");
  return v==nullptr || v[0]!='0';
  }();

AnimBlend::Params prm;

Vec3 vec(const asset::Vec3& v) {
  return Vec3(v.x,v.y,v.z);
  }

asset::Vec3 vec(const Vec3& v) {
  return asset::Vec3(v.x,v.y,v.z);
  }

float dot(const Vec3& a, const Vec3& b) {
  return a.x*b.x + a.y*b.y + a.z*b.z;
  }

Vec3 clampLength(const Vec3& v, float max) {
  const float l = v.length();
  return l>max ? v*(max/l) : v;
  }

Quat mul(const Quat& a, const Quat& b) {
  return Quat(a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z,
              a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
              a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
              a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w);
  }

Quat conj(const Quat& q) {
  return Quat(q.w,-q.x,-q.y,-q.z);
  }

Quat normalize(const Quat& q) {
  const float l = std::sqrt(q.w*q.w + q.x*q.x + q.y*q.y + q.z*q.z);
  return l>0 ? Quat(q.w/l,q.x/l,q.y/l,q.z/l) : Quat(1,0,0,0);
  }

// rotation vector (axis * angle) of a unit quaternion, the short way round
Vec3 rotVec(Quat q) {
  if(q.w<0)
    q = Quat(-q.w,-q.x,-q.y,-q.z);
  const float s = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z);
  if(s<1e-6f)
    return Vec3(q.x,q.y,q.z)*2.f;
  const float angle = 2.f*std::atan2(s,q.w);
  return Vec3(q.x,q.y,q.z)*(angle/s);
  }

Quat fromRotVec(const Vec3& v) {
  const float angle = v.length();
  if(angle<1e-6f)
    return normalize(Quat(1.f,v.x*0.5f,v.y*0.5f,v.z*0.5f));
  const float s = std::sin(angle*0.5f)/angle;
  return Quat(std::cos(angle*0.5f),v.x*s,v.y*s,v.z*s);
  }

Vec3 rotate(const Quat& q, const Vec3& v) {
  const Quat r = mul(mul(q,Quat(0,v.x,v.y,v.z)),conj(q));
  return Vec3(r.x,r.y,r.z);
  }

constexpr size_t alignUp(size_t value, size_t alignment) noexcept {
  return (value + (alignment - 1)) & ~(alignment - 1);
  }

}

static_assert(std::is_nothrow_move_constructible_v<AnimBlend>);
static_assert(std::is_nothrow_move_assignable_v<AnimBlend>);

AnimBlend::BlendSlab::~BlendSlab() {
  clear();
  }

AnimBlend::BlendSlab::BlendSlab(const BlendSlab& other) {
  if(other.count==0)
    return;
  allocate(other.count);
  count = other.count;
  std::copy_n(other.cur,  count, cur);
  std::copy_n(other.drv,  count, drv);
  std::copy_n(other.last, count, last);
  }

AnimBlend::BlendSlab& AnimBlend::BlendSlab::operator=(const BlendSlab& other) {
  if(this==&other)
    return *this;
  if(other.count==0) {
    count = 0;
    return *this;
    }
  if(capacity<other.count)
    allocate(other.count);
  count = other.count;
  std::copy_n(other.cur,  count, cur);
  std::copy_n(other.drv,  count, drv);
  std::copy_n(other.last, count, last);
  return *this;
  }

AnimBlend::BlendSlab::BlendSlab(BlendSlab&& other) noexcept
  :count(other.count), capacity(other.capacity), bytes(other.bytes), storage(other.storage),
   cur(other.cur), drv(other.drv), last(other.last) {
  other.count    = 0;
  other.capacity = 0;
  other.bytes    = 0;
  other.storage  = nullptr;
  other.cur      = nullptr;
  other.drv      = nullptr;
  other.last     = nullptr;
  }

AnimBlend::BlendSlab& AnimBlend::BlendSlab::operator=(BlendSlab&& other) noexcept {
  if(this==&other)
    return *this;
  clear();
  count    = other.count;
  capacity = other.capacity;
  bytes    = other.bytes;
  storage  = other.storage;
  cur      = other.cur;
  drv      = other.drv;
  last     = other.last;
  other.count    = 0;
  other.capacity = 0;
  other.bytes    = 0;
  other.storage  = nullptr;
  other.cur      = nullptr;
  other.drv      = nullptr;
  other.last     = nullptr;
  return *this;
  }

void AnimBlend::BlendSlab::allocate(size_t cap) {
  clear();
  if(cap==0)
    return;
  static_assert(std::is_trivially_copyable_v<Driver>);
  static_assert(std::is_trivially_destructible_v<Driver>);
  static_assert(std::is_trivially_copyable_v<PrevDriver>);
  static_assert(std::is_trivially_destructible_v<PrevDriver>);
  static_assert(std::is_trivially_copyable_v<Sample>);
  static_assert(std::is_trivially_destructible_v<Sample>);

  constexpr size_t PerBoneBytes = sizeof(Driver) + sizeof(PrevDriver) + sizeof(Sample);
  if(cap > (std::numeric_limits<size_t>::max() - 4*Align) / PerBoneBytes)
    throw std::bad_alloc();

  const size_t offCur  = 0;
  const size_t offDrv  = alignUp(offCur  + cap*sizeof(Driver),     alignof(PrevDriver));
  const size_t offLast = alignUp(offDrv  + cap*sizeof(PrevDriver), alignof(Sample));
  const size_t total   = alignUp(offLast + cap*sizeof(Sample),     Align);

  void* mem     = ::operator new(total, std::align_val_t{Align});
  auto* bytePtr = static_cast<std::byte*>(mem);
  storage  = mem;
  capacity = cap;
  bytes    = total;
  cur      = reinterpret_cast<Driver*>(bytePtr + offCur);
  drv      = reinterpret_cast<PrevDriver*>(bytePtr + offDrv);
  last     = reinterpret_cast<Sample*>(bytePtr + offLast);
  std::uninitialized_value_construct_n(cur,  cap);
  std::uninitialized_value_construct_n(drv,  cap);
  std::uninitialized_value_construct_n(last, cap);
  }

void AnimBlend::BlendSlab::clear() noexcept {
  if(storage!=nullptr) {
    ::operator delete(storage, std::align_val_t{Align});
    storage  = nullptr;
    cur      = nullptr;
    drv      = nullptr;
    last     = nullptr;
    count    = 0;
    capacity = 0;
    bytes    = 0;
    } else {
    count = 0;
    }
  }

void AnimBlend::BlendSlab::reset(size_t newCount) {
  if(newCount==0) {
    count = 0;
    return;
    }
  if(capacity<newCount)
    allocate(newCount);
  count = newCount;
  std::fill_n(cur,  count, Driver{});
  std::fill_n(drv,  count, PrevDriver{});
  std::fill_n(last, count, Sample{});
  }

bool AnimBlend::isEnabled() {
  return enabled;
  }

void AnimBlend::setEnabled(bool e) {
  enabled = e;
  Log::i("aniblend: ", e ? "on" : "off");
  }

bool AnimBlend::setParam(std::string_view name, float v) {
  if(name=="min")
    prm.minTime = v;
  else if(name=="scale")
    prm.scale = v;
  else if(name=="max")
    prm.maxTime = v;
  else if(name=="turn")
    prm.turnSpeed = v;
  else if(name=="move")
    prm.moveSpeed = v;
  else if(name=="out")
    prm.outSpeed = v;
  else if(name=="side")
    prm.sideSpeed = v;
  else if(name=="blow")
    prm.blowTime = v;
  else if(name=="ease")
    prm.easeScale = v;
  else if(name=="easemax")
    prm.easeMax = v;
  else
    return false;
  return true;
  }

const AnimBlend::Params& AnimBlend::params() {
  return prm;
  }

void AnimBlend::Curve::init(float x, float v, float t, float vMax) {
  // x >= 0: a length or an angle. Velocity away from zero carries the bone further out first: kept
  // up to vMax. Fast toward zero ends sooner, so the curve does not overshoot zero
  x0 = x;
  t1 = t;
  v0 = std::min(v,vMax);
  if(v0<-1e-4f)
    t1 = std::min(t1,-5.f*x0/v0);
  if(t1<=1e-4f || (x0<=0 && v0<=0)) {
    t1 = 0;
    return;
    }
  const float t2 = t1*t1, t3 = t2*t1, t4 = t3*t1, t5 = t4*t1;
  a0 = std::max((-8.f*v0*t1 - 20.f*x0)/t2, 0.f);
  A  = -(a0*t2 + 6.f*v0*t1 + 12.f*x0)/(2.f*t5);
  B  =  (3.f*a0*t2 + 16.f*v0*t1 + 30.f*x0)/(2.f*t4);
  C  = -(3.f*a0*t2 + 12.f*v0*t1 + 20.f*x0)/(2.f*t3);
  }

float AnimBlend::Curve::at(float t) const {
  if(t>=t1)
    return 0;
  return ((((A*t + B)*t + C)*t + 0.5f*a0)*t + v0)*t + x0;
  }

void AnimBlend::ensureOffsets() {
  if(off.size()<slab.count)
    off.assign(slab.count,Offset());
  }

void AnimBlend::reset(size_t numBones) {
  slab.reset(numBones);
  off.clear();
  pend.clear();
  outTime  = 0;
  lastTime = 0;
  activeOffsets = 0;
  drivenCount   = 0;
  for(auto& w:drivenMask)
    w = 0;
  steadySeq     = nullptr;
  steadyOrigin  = 0;
  dirtyDrivers  = false;
  easeSeq  = nullptr;
  external.clear();
  externalPrevious.clear();
  externalPreviousTime = 0;
  externalDriven = false;
  externalFade = Curve();
  externalStart = 0;
  externalClockPending = false;
  }

void AnimBlend::clearSampleReferences() noexcept {
  // A deferred layer can lose its tracks between drive() and apply(). Preserve
  // the driver and blend history, but no velocity may use a released key.
  for(size_t i=0; i<slab.count; ++i) {
    auto& d = slab.cur[i];
    d.a = d.b = d.before = d.after = nullptr;
    }
  }

void AnimBlend::clear() noexcept {
  slab.clear();
  std::vector<Offset>{}.swap(off);
  std::vector<Switch>{}.swap(pend);
  std::vector<Sample>{}.swap(external);
  std::vector<Sample>{}.swap(externalPrevious);
  externalPreviousTime = 0;
  outTime  = 0;
  lastTime = 0;
  started  = 0;
  activeOffsets = 0;
  drivenCount   = 0;
  for(auto& w:drivenMask)
    w = 0;
  steadySeq     = nullptr;
  steadyOrigin  = 0;
  dirtyDrivers  = false;
  easeSeq       = nullptr;
  lastBlend     = 0;
  externalDriven = false;
  externalFade = Curve();
  externalStart = 0;
  externalClockPending = false;
  }

void AnimBlend::transitionFrom(const Sample* shown, size_t numBones, uint64_t now,
                              const Sample* previous, uint64_t previousTime) {
  numBones = std::min(numBones,slab.count);
  external.assign(shown,shown+numBones);
  externalPrevious.clear();
  externalPreviousTime = 0;
  if(previous!=nullptr && previousTime<now && now-previousTime<=MaxGap) {
    externalPrevious.assign(previous,previous+numBones);
    externalPreviousTime = previousTime;
    }
  for(auto& o:off)
    o = Offset();
  activeOffsets = 0;
  steadySeq = nullptr;
  pend.clear();
  outTime = now;
  lastTime = 0;
  externalDriven = true;
  externalFade = Curve();
  externalStart = now;
  externalClockPending = true;
  }

void AnimBlend::setExternalTarget(const Sample* current, const Sample* next, size_t numBones, float rate) {
  if(current==nullptr || next==nullptr || !std::isfinite(rate) || rate<=0)
    return;
  for(size_t i=0;i<std::min(numBones,slab.count);++i) {
    slab.cur[i].a=current+i;
    slab.cur[i].b=next+i;
    slab.cur[i].rate=rate;
    slab.cur[i].smooth=false;
    }
  }

float AnimBlend::externalWeight(uint64_t now) const {
  if(!externalDriven)
    return 0.f;
  if(externalClockPending || now<=externalStart)
    return 1.f;
  return std::clamp(externalFade.at(float(now-externalStart)*.001f),0.f,1.f);
  }

void AnimBlend::saveExternal(SaveArchive& fout) const {
  fout.write(uint32_t(slab.count),outTime,lastTime,externalStart,externalClockPending);
  auto curve = [&](const Curve& c) {
    fout.write(c.t1,c.x0,c.v0,c.a0,c.A,c.B,c.C);
    };
  curve(externalFade);
  const Offset defaultOff{};
  for(size_t i=0; i<slab.count; ++i) {
    const auto& o = i<off.size() ? off[i] : defaultOff;
    fout.write(o.active,o.start,o.end,o.fade,o.from,o.fadeTime);
    curve(o.rot); curve(o.rotSide); curve(o.pos); curve(o.posSide);
    fout.write(o.axis,o.axisSide,o.dir,o.dirSide,slab.last[i]);
    }
  fout.write(uint32_t(external.size()));
  for(const auto& i:external)
    fout.write(i);
  fout.write(externalPreviousTime,uint32_t(externalPrevious.size()));
  for(const auto& i:externalPrevious)
    fout.write(i);
  }

void AnimBlend::loadExternal(SaveArchive& fin, size_t expectedBones, bool hasVelocityState) {
  uint32_t count = 0;
  fin.read(count);
  if(count!=expectedBones || count==0)
    throw std::runtime_error("Ragdoll blend skeleton mismatch");
  reset(count);
  ensureOffsets();
  fin.read(outTime,lastTime,externalStart,externalClockPending);
  auto finite = [](const auto& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
  auto sample = [&](const Sample& s, bool unused=false) {
    const double q=double(s.rotation.w)*s.rotation.w+double(s.rotation.x)*s.rotation.x+
                   double(s.rotation.y)*s.rotation.y+double(s.rotation.z)*s.rotation.z;
    return finite(s.position) && std::abs(s.position.x)<=1.e8f && std::abs(s.position.y)<=1.e8f &&
           std::abs(s.position.z)<=1.e8f && std::isfinite(s.rotation.w) && finite(s.rotation) &&
           (std::abs(q-1.)<=.001 || (unused && q==0.));
    };
  auto curve = [&](Curve& c, float maxOffset, float maxVelocity, double intervalBound) {
    fin.read(c.t1,c.x0,c.v0,c.a0,c.A,c.B,c.C);
    if(!std::isfinite(c.t1) || c.t1<0 || c.t1>600 || !std::isfinite(c.x0) ||
       !std::isfinite(c.v0) || !std::isfinite(c.a0) || !std::isfinite(c.A) ||
       !std::isfinite(c.B) || !std::isfinite(c.C) || c.x0<0 || c.x0>maxOffset ||
       std::abs(c.v0)>maxVelocity || (c.t1>0 && c.t1<=1.e-4f))
      throw std::runtime_error("Invalid ragdoll blend curve");
    // Serialized coefficients must describe a curve produced by the actual initializer. Checking
    // only its endpoints misses finite polynomials which overflow in the middle of the transition.
    Curve expected;
    expected.init(c.x0,c.v0,c.t1,std::max(c.v0,0.f));
    auto equal=[](float a, float b) {
      return std::abs(double(a)-b)<=32.*std::numeric_limits<float>::epsilon()*
             std::max({1.e-12,std::abs(double(a)),std::abs(double(b))});
      };
    if(!equal(c.t1,expected.t1) || !equal(c.a0,expected.a0) || !equal(c.A,expected.A) ||
       !equal(c.B,expected.B) || !equal(c.C,expected.C))
      throw std::runtime_error("Noncanonical ragdoll blend curve");
    const double t=c.t1, t2=t*t, t3=t2*t, t4=t3*t, t5=t4*t;
    const double bound=std::abs(double(c.x0))+std::abs(double(c.v0))*t+
                       .5*std::abs(double(c.a0))*t2+std::abs(double(c.C))*t3+
                       std::abs(double(c.B))*t4+std::abs(double(c.A))*t5;
    if(!std::isfinite(bound) || bound>intervalBound)
      throw std::runtime_error("Unbounded ragdoll blend curve");
    };
  curve(externalFade,1.f,0.f,100.);
  if(lastTime>outTime || (!externalClockPending && externalStart>outTime) ||
     (externalClockPending && (externalFade.t1!=0 || externalFade.x0!=0)) ||
     (!externalClockPending && externalFade.t1>0 && externalFade.x0!=1.f))
    throw std::runtime_error("Invalid ragdoll blend clock");
  auto direction=[&](const Vec3& v, const Curve& c) {
    const double n=double(v.x)*v.x+double(v.y)*v.y+double(v.z)*v.z;
    return finite(v) && (std::abs(n-1.)<=.001 || (c.t1==0 && n==0.));
    };
  for(size_t i=0; i<count; ++i) {
    auto& o = off[i];
    fin.read(o.active,o.start,o.end,o.fade,o.from,o.fadeTime);
    curve(o.rot,float(M_PI)+.001f,2.f*MaxTurn+.01f,1024.);
    curve(o.rotSide,0.f,2.f*MaxTurn+.01f,1024.);
    curve(o.pos,2.e8f,2.f*MaxSpeed+1.f,1.e12);
    curve(o.posSide,0.f,2.f*MaxSpeed+1.f,1.e12);
    fin.read(o.axis,o.axisSide,o.dir,o.dirSide,slab.last[i]);
    if(!std::isfinite(o.end) || o.end<0 || o.end>600 || !std::isfinite(o.fadeTime) ||
       o.fadeTime!=0 || o.fade || !sample(o.from,true) || !sample(slab.last[i],externalClockPending) ||
       !direction(o.axis,o.rot) || !direction(o.axisSide,o.rotSide) ||
       !direction(o.dir,o.pos) || !direction(o.dirSide,o.posSide) || o.start>outTime ||
       o.end!=std::max({o.rot.t1,o.rotSide.t1,o.pos.t1,o.posSide.t1}) || (o.active && o.end==0))
      throw std::runtime_error("Invalid ragdoll blend offset");
    if(o.active)
      ++activeOffsets;
    }
  uint32_t pending = 0;
  fin.read(pending);
  if(pending!=0 && pending!=count)
    throw std::runtime_error("Invalid pending ragdoll blend pose");
  if(externalClockPending!=(pending!=0))
    throw std::runtime_error("Inconsistent pending ragdoll blend clock");
  external.resize(pending);
  for(auto& i:external) {
    fin.read(i);
    if(!sample(i))
      throw std::runtime_error("Invalid ragdoll blend sample");
    }
  if(hasVelocityState) {
    uint32_t previousCount=0;
    fin.read(externalPreviousTime,previousCount);
    if(previousCount!=0 && (previousCount!=count || pending!=count || externalPreviousTime>=outTime ||
                           outTime-externalPreviousTime>MaxGap))
      throw std::runtime_error("Invalid previous ragdoll blend pose");
    if(previousCount==0 && externalPreviousTime!=0)
      throw std::runtime_error("Invalid previous ragdoll blend time");
    externalPrevious.resize(previousCount);
    for(auto& i:externalPrevious) {
      fin.read(i);
      if(!sample(i))
        throw std::runtime_error("Invalid previous ragdoll blend sample");
      }
    }
  externalDriven = true;
  }

// What the bone switched from: the shown pose and how it moved, carried on to now, against the new
// animation and how that moves (from its key frames)
void AnimBlend::prepare(size_t i, const Sample& target, const Sample& shown, float dtShown, float dtNow) {
  const Driver&     c = slab.cur[i];
  const PrevDriver& d = slab.drv[i];

  Vec3 vel, turn;
  if(dtShown>0) {
    vel  = clampLength((vec(shown.position) - vec(slab.last[i].position))*(1.f/dtShown), MaxSpeed);
    turn = clampLength(rotVec(mul(shown.rotation,conj(slab.last[i].rotation)))*(1.f/dtShown), MaxTurn);
    }
  const Vec3 pos = vec(shown.position) + vel*dtNow;
  const Quat rot = normalize(mul(fromRotVec(turn*dtNow),shown.rotation));

  Vec3 tvel, tturn;
  if(c.a!=nullptr && c.b!=nullptr && c.rate>0 && c.smooth) {
    // on the curve through its keys the animation moves as the curve does at this time, not as the chord
    // between the two keys: over a short step of the curve
    static const float Step = 1.f/32.f;
    const float  t0 = c.t+Step<=1.f ? c.t : 1.f-Step;
    const Sample s0 = AnimSample::mix(c.before,*c.a,*c.b,c.after,t0);
    const Sample s1 = AnimSample::mix(c.before,*c.a,*c.b,c.after,t0+Step);
    tvel  = (vec(s1.position) - vec(s0.position))*(c.rate/Step);
    tturn = rotVec(mul(s1.rotation,conj(s0.rotation)))*(c.rate/Step);
    }
  else if(c.a!=nullptr && c.b!=nullptr && c.rate>0) {
    tvel  = (vec(c.b->position) - vec(c.a->position))*c.rate;
    tturn = rotVec(mul(c.b->rotation,conj(c.a->rotation)))*c.rate;
    if(externalDriven) {
      tvel=clampLength(tvel,MaxSpeed);
      tturn=clampLength(tturn,MaxTurn);
      }
    }

  Quat q = normalize(mul(rot,conj(target.rotation)));
  if(q.w<0)
    q = Quat(-q.w,-q.x,-q.y,-q.z);

  Switch sw;
  sw.bone  = i;
  sw.turn  = rotVec(q);
  sw.angle = sw.turn.length();
  // the offset turns as the shown pose minus the new animation (seen through the offset)
  sw.dturn = turn - rotate(q,tturn);
  sw.move  = pos - vec(target.position);
  sw.len   = sw.move.length();
  sw.dmove = vel - tvel;
  // the MDS: the new animation's blend in, the old one's blend out
  sw.time  = float(std::max(c.in,d.out))*0.001f*prm.scale;
  // stopped at ease: as fast at most as the old one's blend out as a linear fade
  sw.ease  = easeSeq!=nullptr && d.seq==easeSeq && prm.easeScale>0;
  if(sw.ease)
    sw.time = std::max(sw.time,float(d.out)*0.001f*prm.scale*prm.easeScale);
  pend.push_back(sw);
  }

// The switches of this frame: one blend time for all, so that a limb stays one limb on the way (a
// time per bone bent the legs of a stumbling waran apart). A large offset takes longer, not to whip
void AnimBlend::begin(uint64_t now) {
  // the bones out of an animation stopped at ease share a time of their own (the arms and the trunk of one who
  // gestured: no leg among them)
  float time = prm.minTime, ease = prm.minTime;
  bool  blow = false, eased = false, usual = false;
  for(auto& sw:pend) {
    float& t = sw.ease ? ease : time;
    (sw.ease ? eased : usual) = true;
    t = std::max(t,sw.time);
    if(prm.turnSpeed>0)
      t = std::max(t,1.875f*sw.angle/prm.turnSpeed);
    if(prm.moveSpeed>0)
      t = std::max(t,1.875f*sw.len/prm.moveSpeed);
    const auto* seq = slab.cur[sw.bone].seq;
    blow = blow || (weaponBody && seq!=nullptr && seq->data!=nullptr && seq->isAttackAnim());
    }
  time      = std::min(time,std::max(prm.maxTime,prm.minTime));
  ease      = std::min(ease,std::max(prm.easeMax,prm.minTime));
  if(weaponBody && blow) {
    // into a blow nothing is at ease
    time = std::min(time,prm.blowTime);
    ease = time;
    }
  lastBlend = std::max(lastBlend,std::max(usual ? time : 0.f,eased ? ease : 0.f));
  if(externalDriven && externalClockPending) {
    externalFade.init(1.f,0.f,time,0.f);
    externalStart = now;
    externalClockPending = false;
    }

  // an offset and its velocity: a curve along it from its size, one across it from zero; a rotation
  // does not go out past MaxTurnOffset (limit), aside or along
  auto init = [&](Curve& along, Curve& across, const Vec3& dir, Vec3& side, const Vec3& v, float x0, float limit, float over) {
    const float va    = dot(dir,v);
    float       out   = prm.outSpeed*x0/over;
    float       aside = prm.sideSpeed*x0/over;
    if(limit>0) {
      out   = std::min(out,  std::max(limit-x0,0.f)/OutPerSpeed/over);
      aside = std::min(aside,std::sqrt(std::max(limit*limit - x0*x0,0.f))/(SidePeak*over));
      }
    along.init(x0,va,over,out);
    const Vec3  vs = v - dir*va;
    const float s  = vs.length();
    if(s>1e-3f*std::max(x0,1.f)) {
      side = vs*(1.f/s);
      across.init(0,s,over,aside);
      }
    };

  ensureOffsets();
  for(auto& sw:pend) {
    Offset& o = off[sw.bone];
    if(o.active)
      --activeOffsets;
    o = Offset();
    o.start = now;
    const float t = sw.ease ? ease : time;
    if(sw.angle>MinAngle) {
      o.axis = sw.turn*(1.f/sw.angle);
      init(o.rot,o.rotSide,o.axis,o.axisSide,sw.dturn,sw.angle,MaxTurnOffset,t);
      }
    if(sw.len>MinMove) {
      o.dir = sw.move*(1.f/sw.len);
      init(o.pos,o.posSide,o.dir,o.dirSide,sw.dmove,sw.len,0,t);
      }
    o.end    = std::max(std::max(o.rot.t1,o.rotSide.t1),std::max(o.pos.t1,o.posSide.t1));
    o.active = o.end>0;
    if(o.active)
      ++activeOffsets;
    if(log && o.active) {
      char buf[256];
      std::snprintf(buf,sizeof(buf),"aniblend: %llu bone %zu %s -> %s: turn %.1f deg v %.1f/%.1f side %.1f, move %.1f cm v %.0f, t %.3f",
                    (unsigned long long)now,sw.bone,slab.drv[sw.bone].seq ? slab.drv[sw.bone].seq->name.c_str() : "physical",
                    slab.cur[sw.bone].seq ? slab.cur[sw.bone].seq->name.c_str() : "pose",
                    double(sw.angle*180.f/float(M_PI)),double(dot(o.axis,sw.dturn)),double(o.rot.v0),double(o.rotSide.v0),
                    double(sw.len),double(dot(o.dir,sw.dmove)),double(t));
      Log::d(buf);
      }
    }
  pend.clear();
  }

bool AnimBlend::apply(const Sample* raw, Sample* out, size_t numBones, uint64_t now) {
  numBones = std::min(numBones,slab.count);
  const bool extDone = !externalDriven ||
                       (!externalClockPending && drivenCount==slab.count && externalWeight(now)<=0.f);
  if(!dirtyDrivers && activeOffsets==0 && external.empty() && extDone && now>=outTime) {
    const bool next = (now!=outTime);
    if(next)
      easeSeq = nullptr;
    if(drivenCount==slab.count && numBones==slab.count) {
      if(next)
        std::copy_n(out,numBones,slab.last);
      std::copy_n(raw,numBones,out);
      } else if(numBones<=256) {
      const size_t words = (numBones+63)>>6;
      for(size_t w=0; w<words; ++w) {
        uint64_t bits = drivenMask[w];
        if(w+1==words && (numBones&63)!=0)
          bits &= (uint64_t(1)<<(numBones&63)) - 1;
        while(bits!=0) {
          const size_t i = (w<<6) + size_t(std::countr_zero(bits));
          bits &= bits - 1;
          if(next)
            slab.last[i] = out[i];
          out[i] = raw[i];
          }
        }
      } else {
      for(size_t i=0; i<numBones; ++i) {
        if(slab.cur[i].seq==nullptr)
          continue;
        if(next)
          slab.last[i] = out[i];
        out[i] = raw[i];
        }
      }
    if(next) {
      lastTime = outTime;
      outTime  = now;
      }
    return false;
    }

  if(now<outTime) {
    // the time went back (a save loaded): nothing to blend from
    for(auto& o:off)
      o.active = false;
    activeOffsets = 0;
    outTime  = 0;
    lastTime = 0;
    }

  const bool  next    = (now!=outTime);
  const float dtShown = (lastTime>0 && outTime>lastTime && outTime-lastTime<=MaxGap) ? float(outTime-lastTime)*0.001f : 0.f;
  const float dtNow   = (outTime>0 && next) ? float(std::min(now-outTime,MaxGap))*0.001f : 0.f;

  // Start from the physical pose without advancing its position, preserving its measured velocity
  // and subtracting the finished target's velocity just like an ordinary animation switch.
  if(!external.empty()) {
    for(size_t i=0; i<std::min(numBones,external.size()); ++i) {
      out[i] = external[i];
      const bool known=externalPrevious.size()==external.size() && externalPreviousTime<outTime &&
                       outTime-externalPreviousTime<=MaxGap;
      slab.last[i] = known ? externalPrevious[i] : external[i];
      const float dt=known ? float(outTime-externalPreviousTime)*.001f : 0.f;
      prepare(i,raw[i],external[i],dt,0.f);
      started++;
      }
    external.clear();
    externalPrevious.clear();
    externalPreviousTime=0;
    }

  // the switches first: they start from the pose shown, before it changes
  for(size_t i=0; i<numBones; ++i) {
    const Driver&     c = slab.cur[i];
    const PrevDriver& d = slab.drv[i];
    if(c.seq==nullptr || d.seq==nullptr || (c.seq==d.seq && c.sAnim==d.sAnim))
      continue;
    started++;
    if(enabled) {
      prepare(i,raw[i],out[i],dtShown,dtNow);
      continue;
      }
    ensureOffsets();
    Offset& o  = off[i];
    if(o.active)
      --activeOffsets;
    o          = Offset();
    o.fade     = true;
    o.from     = out[i];
    o.start    = now;
    o.fadeTime = float(std::max(c.in,c.out))*0.001f;
    o.active   = o.fadeTime>0;
    if(o.active)
      ++activeOffsets;
    lastBlend  = std::max(lastBlend,o.fadeTime);
    }
  if(!pend.empty())
    begin(now);
  if(next)
    easeSeq = nullptr;

  bool blending = externalDriven && externalWeight(now)>0.f;
  const bool hasOffsets = !off.empty();
  for(size_t i=0; i<numBones; ++i) {
    const Driver& c = slab.cur[i];
    if(c.seq==nullptr && !externalDriven)
      continue;
    PrevDriver& d    = slab.drv[i];
    const bool fresh = (d.seq==nullptr);
    d.seq   = c.seq;
    d.sAnim = c.sAnim;
    d.out   = c.out;

    Sample  res = raw[i];
    if(hasOffsets) {
      Offset& o = off[i];
      if(o.active && o.fade) {
        const float t = float(now-o.start)*0.001f;
        if(t>=o.fadeTime) {
          o.active = false;
          --activeOffsets;
          } else {
          res      = mix(o.from,raw[i],t/o.fadeTime);
          blending = true;
          }
        }
      else if(o.active) {
        const float t = float(now-o.start)*0.001f;
        if(t>=o.end) {
          o.active = false;
          --activeOffsets;
          } else {
          if(t<o.rot.t1 || t<o.rotSide.t1)
            res.rotation = normalize(mul(fromRotVec(o.axis*o.rot.at(t) + o.axisSide*o.rotSide.at(t)),raw[i].rotation));
          if(t<o.pos.t1 || t<o.posSide.t1)
            res.position = vec(vec(raw[i].position) + o.dir*o.pos.at(t) + o.dirSide*o.posSide.at(t));
          blending = true;
          }
        }
      }
    if(next)
      slab.last[i] = fresh ? res : out[i];
    out[i] = res;
    }

  if(numBones==slab.count)
    dirtyDrivers = false;
  if(next) {
    lastTime = outTime;
    outTime  = now;
    }
  return blending;
  }

void AnimBlend::probe(Probe& p) {
  p.valid   = slab.count>0;
  p.active  = 0;
  p.angle   = 0;
  p.started = started;
  p.time    = lastBlend;
  started   = 0;
  lastBlend = 0;
  const float t = float(outTime)*0.001f;
  for(auto& o:off) {
    if(!o.active || o.fade)
      continue;
    p.active++;
    p.angle = std::max(p.angle,o.rot.at(t - float(o.start)*0.001f)*180.f/float(M_PI));
    }
  }
