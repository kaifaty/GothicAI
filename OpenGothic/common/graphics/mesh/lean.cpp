#include "lean.h"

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

using namespace Tempest;
using namespace IkMath;

namespace {

constexpr float Deg        = float(M_PI)/180.f;
constexpr float Gravity    = 981.f;     // cm/s^2
constexpr float RollShare  = 0.6f;      // of the lean the physics asks for (v*w/g): a game runner leans less
constexpr float MaxRoll    = 14.f*Deg;
constexpr float RollFrom   = 150.f;     // cm/s: walking does not lean into a turn...
constexpr float RollFull   = 260.f;     // ...running does
constexpr float PitchUp    = 25.f*Deg;  // trunk forward per unit of slope (rise over run) uphill...
constexpr float PitchDown  = 12.f*Deg;  // ...and back downhill
constexpr float MaxPitchUp = 14.f*Deg;
constexpr float MaxPitchDown = 6.f*Deg;
constexpr float PitchFull  = 300.f;     // cm/s: slower leans less on a slope
constexpr float SpeedLag   = 0.15f;     // seconds
constexpr float TurnLag    = 0.05f;     // the turn is taken nearly as it is: the lean smooths itself
constexpr float SlopeLag   = 0.35f;
constexpr float LeanLag    = 0.15f;
constexpr float MaxLeanSpeed = 60.f*Deg; // per second
constexpr float MaxSpeed   = 1500.f;    // cm/s: moved faster - a teleport
constexpr float MinMove    = 20.f;      // cm/s: slower the slope is not measured
constexpr float Snap       = 0.0005f;

bool enabled = []() {
  const char* v = std::getenv("OPENGOTHIC_LEAN");
  return v==nullptr || v[0]!='0';
  }();

float lag(float dt, float tau) {
  return 1.f - std::exp(-dt/tau);
  }

// v toward target: smoothed, not faster than maxRate per second
void approach(float& v, float target, float dt, bool& changed) {
  float nv = v + std::clamp((target-v)*lag(dt,LeanLag), -MaxLeanSpeed*dt, MaxLeanSpeed*dt);
  if(std::abs(target-nv)<Snap)
    nv = target;
  if(nv!=v)
    changed = true;
  v = nv;
  }

}

Lean::Probe Lean::playerProbe;
Lean::Probe Lean::subjectProbe;
const void* Lean::probeNpc = nullptr;

bool Lean::isEnabled() {
  return enabled;
  }

void Lean::setEnabled(bool e) {
  enabled = e;
  Log::i("lean: ", e ? "on" : "off");
  }

struct Lean::Rig final {
  struct Span final {
    uint32_t offset = 0;
    uint32_t count  = 0;
    };

  size_t                spine = size_t(-1), lfoot = size_t(-1), rfoot = size_t(-1);
  Span                  spineTree, lfootTree, rfootTree;
  std::vector<uint16_t> treeData;

  std::span<const uint16_t> view(Span s) const noexcept {
    return s.count == 0 ? std::span<const uint16_t>{}
                        : std::span<const uint16_t>(treeData.data() + s.offset, s.count);
    }

  size_t memoryBytes() const noexcept {
    return sizeof(*this) + treeData.capacity() * sizeof(uint16_t);
    }
  };

std::shared_ptr<const Lean::Rig> Lean::buildRig(const Skeleton* sk) {
  if(sk==nullptr || sk->nodes.empty() || sk->nodes.size()>size_t(std::numeric_limits<uint16_t>::max()))
    return nullptr;

  const auto& nodes = sk->nodes;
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

  size_t spine = sk->findRole(BoneRole::Spine);
  if(spine==size_t(-1))
    spine = sk->findRole(BoneRole::Spine1);
  const size_t lfoot = sk->findRole(BoneRole::LeftFoot);
  const size_t rfoot = sk->findRole(BoneRole::RightFoot);
  if(spine==size_t(-1) || lfoot==size_t(-1) || rfoot==size_t(-1) ||
     spine>=nodes.size() || lfoot>=nodes.size() || rfoot>=nodes.size() ||
     !hasRootPath(spine) || !hasRootPath(lfoot) || !hasRootPath(rfoot))
    return nullptr;

  size_t totalElems = 0;
  for(size_t i=0; i<nodes.size(); ++i) {
    if(isUnder(i,spine))
      ++totalElems;
    if(isUnder(i,lfoot))
      ++totalElems;
    if(isUnder(i,rfoot))
      ++totalElems;
    }

  auto built = std::make_shared<Rig>();
  built->spine = spine;
  built->lfoot = lfoot;
  built->rfoot = rfoot;
  built->treeData.reserve(totalElems);

  auto appendTree = [&](size_t root) -> Rig::Span {
    const uint32_t offset = uint32_t(built->treeData.size());
    for(size_t i=0; i<nodes.size(); ++i)
      if(isUnder(i,root))
        built->treeData.push_back(uint16_t(i));
    return {offset, uint32_t(built->treeData.size()) - offset};
    };

  built->spineTree = appendTree(spine);
  built->lfootTree = appendTree(lfoot);
  built->rfootTree = appendTree(rfoot);
  return built;
  }

std::shared_ptr<const Lean::Rig> Lean::cachedRig(const Skeleton* sk) {
  if(sk==nullptr)
    return nullptr;
  return sk->leanRigCache().getOrBuild<Rig>([sk](size_t& outBytes) {
    auto built = buildRig(sk);
    outBytes = built ? built->memoryBytes() : 0;
    return built;
    });
  }

bool Lean::isValidFor(const Skeleton* sk) {
  return cachedRig(sk)!=nullptr;
  }

void Lean::probeDefault(const Skeleton* sk, Probe& p) {
  Lean def;
  def.rig = cachedRig(sk);
  def.probe(p);
  }

void Lean::setSkeleton(const Skeleton* sk) {
  *this = Lean();
  rig = cachedRig(sk);
  }

bool Lean::update(const Input& in) {
  if(rig==nullptr)
    return false;

  if(!in.active && in.grounded && enabled && in.dt>0 && isSettledAt(in.position)) {
    const Vec3 f = normalize(Vec3(in.forward.x,0,in.forward.z));
    if(length(f)>0.5f) {
      forward = f;
      return false;
      }
    }

  const float dt      = float(in.dt)/1000.f;
  const Vec3  f       = normalize(Vec3(in.forward.x,0,in.forward.z));
  // the body's way is followed while it stands too: a stop brakes after the run's state has ended
  const bool  track   = (in.active || in.grounded) && enabled && dt>0.f && length(f)>0.5f;
  const bool  on      = in.active && track;
  bool        changed = false;

  if(track) {
    const Vec3  d     = in.position - prevPos;
    const float dh    = std::sqrt(d.x*d.x + d.z*d.z);
    const bool  jump  = !moving || dh>MaxSpeed*dt;
    if(jump) {
      // the first step, or a teleport: nothing to measure yet
      speed = 0;
      turn  = 0;
      LeanAccel::reset(accel);
      } else {
      speed += (dh/dt - speed)*lag(dt,SpeedLag);
      if(dh==0.f && speed<1e-3f)
        speed = 0.f;
      LeanAccel::step(accel,dot(Vec3(d.x,0,d.z),f)/dt,dt);
      if(on) {
        const Vec3  left = normalize(cross(forward,Up));
        const float w    = dot(f-forward,left)/dt;
        turn  += (w - turn)*lag(dt,TurnLag);
        if(dh>MinMove*dt) {
          // along the facing: walking backwards up a slope leans back
          const float s = d.y/dh * (dot(Vec3(d.x,0,d.z),f)<0 ? -1.f : 1.f);
          slope += (std::clamp(s,-1.5f,1.5f) - slope)*lag(dt,SlopeLag);
          }
        } else {
        turn  = 0;
        slope = 0;
        }
      }
    prevPos = in.position;
    forward = f;
    moving  = true;
    } else {
    moving = false;
    speed  = 0;
    turn   = 0;
    slope  = 0;
    LeanAccel::reset(accel);
    }

  float rollGoal = 0, pitchGoal = 0;
  if(on) {
    const float v     = speed;
    const float share = std::clamp((v-RollFrom)/(RollFull-RollFrom), 0.f, 1.f)*RollShare;
    rollGoal  = std::clamp(std::atan(v*std::abs(turn)/Gravity)*share, 0.f, MaxRoll)*(turn<0 ? -1.f : 1.f);
    const float k = std::clamp(v/PitchFull, 0.f, 1.f);
    pitchGoal = slope>0 ? std::min(slope*PitchUp, MaxPitchUp)*k : std::max(slope*PitchDown, -MaxPitchDown)*k;
    }
  if(track && LeanAccel::enabled())
    pitchGoal += LeanAccel::pitch(accel);
  approach(roll, rollGoal, dt,changed);
  approach(pitch,pitchGoal,dt,changed);
  return changed;
  }

void Lean::apply(Matrix4x4* tr, size_t numBones, const Vec3& ground) {
  if(rig==nullptr || (roll==0.f && pitch==0.f))
    return;
  const auto& r         = *rig;
  const auto  spineSpan = r.view(r.spineTree);
  const auto  lfootSpan = r.view(r.lfootTree);
  const auto  rfootSpan = r.view(r.rfootTree);
  if(spineSpan.empty() || lfootSpan.empty() || rfootSpan.empty() ||
     spineSpan.back()>=numBones || lfootSpan.back()>=numBones || rfootSpan.back()>=numBones ||
     r.spine>=numBones || r.lfoot>=numBones || r.rfoot>=numBones)
    return;
  // the trunk leans forward or back around its base
  if(pitch!=0.f)
    rotateAbout(tr,spineSpan,axisAngle(normalize(cross(Up,forward)),pitch),position(tr[r.spine]));
  if(roll!=0.f) {
    // the whole body leans into the turn around the ground under it; the feet stay flat
    const Vec3 axis = normalize(cross(Up,cross(forward,Up)));
    rotateAll(tr,numBones,axisAngle(axis,roll),ground);
    rotateAbout(tr,lfootSpan,axisAngle(axis,-roll),position(tr[r.lfoot]));
    rotateAbout(tr,rfootSpan,axisAngle(axis,-roll),position(tr[r.rfoot]));
    }
  }

void Lean::probe(Probe& p) const {
  if(rig==nullptr) {
    p = Probe();
    return;
    }
  p.valid  = true;
  p.active = roll!=0.f || pitch!=0.f;
  p.roll   = roll/Deg;
  p.pitch  = pitch/Deg;
  p.speed  = speed;
  p.turn   = turn/Deg;
  p.slope  = std::atan(slope)/Deg;
  p.accel  = accel.accel;
  }
