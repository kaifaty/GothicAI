#include "gaze.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

#include "ikmath.h"
#include "skeleton.h"

using namespace Tempest;
using namespace IkMath;

namespace {

constexpr float Deg          = float(M_PI)/180.f;
constexpr float MaxHeadYaw   = 65.f*Deg;  // the head alone
constexpr float MaxChestYaw  = 25.f*Deg;  // the chest joins for larger turns...
constexpr float MaxWaistYaw  = 20.f*Deg;  // ...and the waist
constexpr float HeadShare    = 0.7f;      // of a turn the head takes this part, the rest the body
constexpr float GiveUp       = 150.f*Deg; // the partner further behind the back: stop looking
constexpr float MaxPitchUp   = 30.f*Deg;
constexpr float MaxPitchDown = 35.f*Deg;
constexpr float ChestPitch   = 0.25f;     // part of looking up or down the chest does
constexpr float TurnRate     = 6.f;       // 1/s, how fast the turn follows the partner
constexpr float BlendTime    = 0.4f;      // seconds, turning to the partner and back...
constexpr float MaxTurnSpeed = 180.f*Deg; // ...but not faster than this: a large turn takes longer
constexpr float MaxTrackSpeed= 270.f*Deg; // following the partner, or turning to another one
constexpr float MaxAnimYaw   = 50.f*Deg;  // the turn of the head the animation does, the gaze takes out
constexpr float AnimLag      = 0.12f;     // seconds: of the head up and down only the slow part (a nod stays)
constexpr float MaxAnimPitch = 30.f*Deg;
// the hands gesture (Input::steady): the head is held against all the gesture's animation gives it. The dialog
// gestures of Gothic II bend the head up to 35 degrees down and tilt it up to 32 to a side
constexpr float MaxSteadyPitch = 45.f*Deg;
constexpr float MaxSteadyRoll  = 45.f*Deg;
constexpr float SteadyIn     = 0.15f;     // seconds, the hold coming over a head the animation already moved...
constexpr float SteadyNone   = 0.3f*Deg;  // ...moved less than this (a gesture starts from the stance): it is whole at once
constexpr float SteadyOut    = 0.25f;     // the caller holds it until the gesture has blended out
constexpr float FaceAxisCos  = 0.85f;     // the axis of the face is picked when the head looks this close to forward
constexpr float MaxFaceDown  = 0.8f;      // the face looks further down or up (a bent head): its turn is not known
constexpr float Snap         = 0.002f;
constexpr float ShiftJump    = 15.f*Deg;  // the target moved this far in one update: the eyes jump

bool gestureHead = []() {
  const char* v = std::getenv("OPENGOTHIC_GESTURE_HEAD");
  return v==nullptr || v[0]!='0';
  }();

void approach(float& v, float target, float k, float maxStep, bool& changed) {
  float nv = v + std::clamp((target-v)*k, -maxStep, maxStep);
  if(std::abs(target-nv)<Snap)
    nv = target;
  if(nv!=v)
    changed = true;
  v = nv;
  }

Vec3 axis(const Matrix4x4& m, int k) {
  return normalize(Vec3(m.at(k,0), m.at(k,1), m.at(k,2)));
  }

float smooth(float w) {
  return w*w*(3.f - 2.f*w);
  }

// how far the head is tilted to a side: the turn around the face axis that takes it there from upright
float tiltOf(const Vec3& face, const Vec3& up) {
  const Vec3 fh = Vec3(face.x,0,face.z);
  if(length(fh)<0.2f)
    return 0.f; // looks straight up or down: a tilt is a turn there
  const Vec3 side    = cross(Up,normalize(fh));
  const Vec3 upright = normalize(cross(face,side));
  return std::atan2(-dot(up,side),dot(up,upright));
  }

// where the body faces, from the hip joints: y up, the left hip on the left
Vec3 hipsForward(const Vec3& left, const Vec3& right) {
  const Vec3 f = cross(Up,left-right);
  return Vec3(f.x,0,f.z);
  }

// angle around Up that turns horizontal unit vector a toward b
float yawBetween(const Vec3& a, const Vec3& b) {
  return std::atan2(dot(cross(Up,a),b), dot(a,b));
  }

}

bool Gaze::enabledFlag = []() {
  const char* v = std::getenv("OPENGOTHIC_GAZE");
  return v==nullptr || v[0]!='0';
  }();

Gaze::Probe Gaze::playerProbe;
Gaze::Probe Gaze::subjectProbe;
const void* Gaze::probeNpc = nullptr;

void Gaze::setEnabled(bool e) {
  enabledFlag = e;
  Log::i("gaze: ", e ? "on" : "off");
  }

bool Gaze::holdsGestureHead() {
  return gestureHead;
  }

void Gaze::setGestureHead(bool e) {
  gestureHead = e;
  Log::i("gesture head: ", e ? "held" : "free");
  }

void Gaze::setSkeleton(const Skeleton* sk) {
  *this = Gaze();
  if(sk==nullptr)
    return;

  auto& nodes = sk->nodes;
  auto  isUnder = [&](size_t id, size_t root) {
    for(size_t i=id; i<nodes.size(); i=nodes[i].parent)
      if(i==root)
        return true;
    return false;
    };
  auto  tree = [&](size_t root, std::vector<size_t>& out) {
    for(size_t i=0; root!=size_t(-1) && i<nodes.size(); ++i)
      if(isUnder(i,root))
        out.push_back(i);
    };

  lthigh = sk->findRole(BoneRole::LeftThigh);
  rthigh = sk->findRole(BoneRole::RightThigh);
  head   = sk->findRole(BoneRole::Head);
  chest  = sk->findRole(BoneRole::Chest);
  waist  = sk->findRole(BoneRole::Spine1);
  if(waist==chest)
    waist = size_t(-1);
  if(head==size_t(-1))
    return;
  if(chest!=size_t(-1) && !isUnder(head,chest))
    chest = size_t(-1);
  if(waist!=size_t(-1) && (chest==size_t(-1) || !isUnder(chest,waist)))
    waist = size_t(-1);
  tree(head, headTree);
  tree(chest,chestTree);
  tree(waist,waistTree);

  // the face looks along the axis of the head bone closest to the facing of the bind pose, where the
  // head is upright (an npc may be bent over a cauldron all the time)
  if(lthigh!=size_t(-1) && rthigh!=size_t(-1) && sk->tr.size()==nodes.size()) {
    const Vec3 f = hipsForward(position(sk->tr[lthigh]),position(sk->tr[rthigh]));
    if(length(f)>1.f) {
      const Vec3 fn   = normalize(Vec3(f.x,0,f.z));
      float      best = 0;
      for(int k=0; k<3; ++k) {
        const float c = dot(axis(sk->tr[head],k),fn);
        if(std::abs(c)>std::abs(best)) {
          best     = c;
          faceAxis = k;
          faceSign = c>0 ? 1.f : -1.f;
          }
        }
      faceFixed = std::abs(best)>FaceAxisCos;
      if(!faceFixed)
        faceAxis = -1;
      }
    // and which of the other axes points up there: the tilt of the head is counted from it
    float up = 0;
    for(int k=0; faceFixed && k<3; ++k) {
      const float c = axis(sk->tr[head],k).y;
      if(k!=faceAxis && std::abs(c)>std::abs(up)) {
        up     = c;
        upAxis = k;
        upSign = c>0 ? 1.f : -1.f;
        }
      }
    if(std::abs(up)<=FaceAxisCos)
      upAxis = -1;
    }
  valid = true;
  }

void Gaze::clear() {
  source    = Source::None;
  tracking  = false;
  weight    = 0.f;
  yaw       = 0.f;
  pitch     = 0.f;
  yawGoal   = 0.f;
  pitchGoal = 0.f;
  lastGoal  = 0.f;
  steadyW   = 0.f;
  talk      = {};
  for(float& p : parts)
    p = 0.f;
  }

bool Gaze::update(const Input& in) {
  if(!valid)
    return false;

  const float dt      = float(in.dt)/1000.f;
  bool        changed = false;
  bool        on      = in.active && enabledFlag;
  const bool  hold    = in.steady && enabledFlag;
  headOnly = in.headOnly;
  if(in.talk.x!=talk.x || in.talk.y!=talk.y || in.talk.z!=talk.z) {
    talk    = in.talk;
    changed = true;
    }
  if(on)
    source = in.source;

  npcForward = normalize(Vec3(in.forward.x,0,in.forward.z));
  eyes       = in.eyes;
  eyesAt     = in.eyesAt;
  if(!on && (hold || steadyW>0.f)) {
    // held against a gesture without one to look at: the head faces where the body does
    const Vec3 f = length(hips)>0.5f ? hips : npcForward;
    if(length(f)>0.5f)
      forward = f;
    }
  if(on) {
    // the body facing: the hips as animated (at a mob the animation may turn the whole body), or the npc's
    const Vec3 f = length(hips)>0.5f ? hips : npcForward;
    if(tracking && weight>0.f && length(f)>0.5f && length(forward)>0.5f) {
      // the body turns under the head (to the one it looks at, say): the head keeps looking there
      const float turn = yawBetween(forward,f);
      if(turn!=0.f) {
        yaw    -= turn;
        changed = true;
        }
      }
    forward = f;
    target  = in.target;
    // from the eyes as the last pose drew them: the head turned so moves them, the next update aims from there
    const Vec3 d  = target - (eyes && eyesKnown ? eyesPos : headPos);
    const Vec3 dh = Vec3(d.x,0,d.z);
    const float y = length(dh)>1.f ? yawBetween(forward,normalize(dh)) : 0.f;
    if(length(dh)<=1.f || length(forward)<0.5f || std::abs(y)>GiveUp) {
      on = false;
      } else {
      const float maxYaw = headOnly ? MaxHeadYaw : MaxHeadYaw+MaxChestYaw+MaxWaistYaw;
      yawGoal   = std::clamp(y, -maxYaw, maxYaw);
      pitchGoal = std::clamp(std::atan2(d.y,length(dh)), -MaxPitchDown, MaxPitchUp);
      yaw       = std::clamp(yaw, -maxYaw, maxYaw);
      }
    }
  // the eyes go to another place: to the partner, away from it, or the partner is elsewhere at once
  if(on!=tracking || (on && std::abs(yawGoal-lastGoal)>ShiftJump))
    ++shifts;
  lastGoal = yawGoal;
  tracking = on;

  // the animation bends the head up and down too (down to a book): follow its slow part
  const float prevAp = animPitchLp;
  animPitchLp += (animPitch-animPitchLp)*(1.f - std::exp(-dt/AnimLag));
  if((weight>0.f || steadyW>0.f) && std::abs(animPitchLp-prevAp)>Snap*0.1f)
    changed = true;

  // the hands gesture: the head is held against the gesture's animation
  const float prevS = steadyW;
  steadyW = hold ? std::min(1.f, steadyW + dt/SteadyIn) : std::max(0.f, steadyW - dt/SteadyOut);
  // nothing to take out yet (beyond what the gaze takes out already): fading in would let the first frames of the
  // gesture through
  if(hold && std::abs(animRoll)<SteadyNone && std::abs(animPitch-animPitchLp)<SteadyNone &&
     (weight>=1.f || (std::abs(animYaw)<SteadyNone && std::abs(animPitch)<SteadyNone)))
    steadyW = 1.f;
  if(steadyW!=prevS)
    changed = true;

  const float prevW = weight;
  const float angle = std::max(std::abs(on && prevW<=0.f ? yawGoal : yaw), Snap);
  const float dw    = std::min(dt/BlendTime, MaxTurnSpeed*dt/angle);
  if(on)
    weight = std::min(1.f, weight + dw); else
    weight = std::max(0.f, weight - dw);
  if(weight!=prevW)
    changed = true;
  if(weight<=0.f) {
    yaw    = 0;
    pitch  = 0;
    source = Source::None;
    return changed;
    }
  if(prevW<=0.f) {
    // turning to the partner: the weight fades the turn in
    yaw   = yawGoal;
    pitch = pitchGoal;
    return true;
    }
  if(on) {
    const float k = 1.f - std::exp(-TurnRate*dt);
    approach(yaw,  yawGoal,  k,MaxTrackSpeed*dt,changed);
    approach(pitch,pitchGoal,k,MaxTrackSpeed*dt,changed);
    }
  return changed;
  }

void Gaze::syncFromSkeleton(const Matrix4x4* tr, size_t numBones) {
  if(!valid || head>=numBones || (!headTree.empty() && headTree.back()>=numBones) ||
     (!chestTree.empty() && chestTree.back()>=numBones) || (!waistTree.empty() && waistTree.back()>=numBones))
    return;
  headPos = position(tr[head]);
  hips    = {};
  if(lthigh<numBones && rthigh<numBones) {
    const Vec3 f = hipsForward(position(tr[lthigh]),position(tr[rthigh]));
    if(length(f)>1.f)
      hips = normalize(f);
    }
  }

void Gaze::apply(Matrix4x4* tr, size_t numBones) {
  if(!valid || head>=numBones || (!headTree.empty() && headTree.back()>=numBones) ||
     (!chestTree.empty() && chestTree.back()>=numBones) || (!waistTree.empty() && waistTree.back()>=numBones))
    return;
  headPos = position(tr[head]);
  hips    = {};
  if(lthigh<numBones && rthigh<numBones) {
    const Vec3 f = hipsForward(position(tr[lthigh]),position(tr[rthigh]));
    if(length(f)>1.f)
      hips = normalize(f);
    }

  // When gaze is completely idle (no tracking, no steady-hold, no talk head motion),
  // headPos and hips stay current for the first active frame, while trig extraction
  // (atan2/asin) and bone rotations are skipped.
  if(weight<=0.f && steadyW<=0.f && !tracking && talk.x==0.f && talk.y==0.f && talk.z==0.f) {
    parts[0] = parts[1] = parts[2] = 0;
    error    = -1;
    return;
    }

  // without a bind pose to tell: the axis of the head bone closest to the body facing, as animated;
  // kept while the animation turns the head far (into a turn), another axis would come closer then
  if(!faceFixed && length(forward)>0.5f) {
    float best = 0;
    int   ax   = -1;
    for(int k=0; k<3; ++k) {
      const float c = dot(axis(tr[head],k),forward);
      if(std::abs(c)>std::abs(best)) {
        best = c;
        ax   = k;
        }
      }
    if(faceAxis<0 || std::abs(best)>FaceAxisCos) {
      faceAxis = ax;
      faceSign = best>0 ? 1.f : -1.f;
      }
    }

  // the facing of the head as animated, from the body facing
  if(faceAxis>=0 && length(forward)>0.5f) {
    const Vec3 fa = axis(tr[head],faceAxis)*faceSign;
    const Vec3 fh = Vec3(fa.x,0,fa.z);
    animYaw   = std::abs(fa.y)<MaxFaceDown ? yawBetween(forward,normalize(fh)) : 0.f;
    animPitch = std::asin(std::clamp(fa.y,-1.f,1.f));
    animRoll  = upAxis>=0 ? tiltOf(fa,axis(tr[head],upAxis)*upSign) : 0.f;
    }

  parts[0] = parts[1] = parts[2] = 0;
  error    = -1;
  // held against a gesture: as much as it looks at the partner at least (without one: the head faces forward)
  const float steady = smooth(steadyW);
  const float take   = std::max(weight,steady);
  if(take>0.f) {
    const float y = yaw*weight;
    const float p = pitch*weight;
    // the head takes out what the animation turned it by, so it looks at the partner; of its bend up and down the
    // slow part, held against a gesture the quick part too
    const float maxAp = MaxAnimPitch + (MaxSteadyPitch-MaxAnimPitch)*steady;
    const float ay = std::clamp(animYaw,-MaxAnimYaw,MaxAnimYaw)*take;
    const float ap = std::clamp(animPitchLp + (animPitch-animPitchLp)*steady,-maxAp,maxAp)*take;
    // the head turns first, the chest and the waist take what is left (not with the head only)
    float hy = std::clamp(y*(headOnly || chest==size_t(-1) ? 1.f : HeadShare), -MaxHeadYaw, MaxHeadYaw);
    float cy = 0, wy = 0;
    if(!headOnly && chest!=size_t(-1)) {
      const float rest = y - hy;
      cy = std::clamp(rest*(waist==size_t(-1) ? 1.f : 0.55f), -MaxChestYaw, MaxChestYaw);
      wy = waist==size_t(-1) ? 0.f : std::clamp(rest-cy, -MaxWaistYaw, MaxWaistYaw);
      hy = std::clamp(y-cy-wy, -MaxHeadYaw, MaxHeadYaw);
      }
    if(wy!=0.f)
      rotateAbout(tr,waistTree,axisAngle(Up,wy),position(tr[waist]));
    if(cy!=0.f)
      rotateAbout(tr,chestTree,axisAngle(Up,cy),position(tr[chest]));
    hy -= ay;
    if(hy!=0.f)
      rotateAbout(tr,headTree, axisAngle(Up,hy),position(tr[head]));

    // up and down around the line through the shoulders, turned with the body
    const Vec3  f   = mul(axisAngle(Up,y),forward);
    const Vec3  lat = normalize(cross(f,Up));
    const float cp  = (headOnly || chest==size_t(-1)) ? 0.f : p*ChestPitch;
    const float hp  = p - cp - ap;
    if(cp!=0.f)
      rotateAbout(tr,chestTree,axisAngle(lat,cp),position(tr[chest]));
    if(hp!=0.f)
      rotateAbout(tr,headTree, axisAngle(lat,hp),position(tr[head]));

    parts[0] = hy;
    parts[1] = cy;
    parts[2] = wy;
    }

  // held against a gesture: the tilt to a side its animation gives (the gaze knows none of its own) goes too
  if(steady>0.f && upAxis>=0 && faceAxis>=0) {
    const Vec3  fa = axis(tr[head],faceAxis)*faceSign;
    const float r  = std::clamp(tiltOf(fa,axis(tr[head],upAxis)*upSign),-MaxSteadyRoll,MaxSteadyRoll)*steady;
    if(r!=0.f)
      rotateAbout(tr,headTree,axisAngle(fa,-r),position(tr[head]));
    }

  // the head moving with the voice (TalkGestures): around the neck, after the turn to the partner
  if(talk.x!=0.f || talk.y!=0.f || talk.z!=0.f) {
    const Vec3 body = length(forward)>0.5f ? forward : npcForward;
    if(length(body)>0.5f) {
      const Vec3 f   = mul(axisAngle(Up,yaw*weight),body);
      const Vec3 lat = normalize(cross(f,Up));
      const Vec3 at  = position(tr[head]);
      if(talk.y!=0.f)
        rotateAbout(tr,headTree,axisAngle(Up,talk.y),at);
      if(talk.x!=0.f)
        rotateAbout(tr,headTree,axisAngle(lat,talk.x),at);
      if(talk.z!=0.f)
        rotateAbout(tr,headTree,axisAngle(f,talk.z),at);
      }
    }

  eyesKnown = eyes;
  if(eyes) {
    eyesPos = eyesAt;
    tr[head].project(eyesPos);
    }
  if(faceAxis>=0) {
    facing = axis(tr[head],faceAxis)*faceSign;
    roll   = upAxis>=0 ? tiltOf(facing,axis(tr[head],upAxis)*upSign) : 0.f;
    const Vec3 d = normalize(target - (eyesKnown ? eyesPos : position(tr[head])));
    if(weight>0.f && length(d)>0.5f)
      error = std::acos(std::clamp(dot(facing,d),-1.f,1.f))/Deg;
    }
  }

void Gaze::probe(Probe& p) const {
  p.valid     = valid;
  p.active    = weight>0.f;
  p.source    = source;
  p.weight    = weight;
  p.yaw       = yaw/Deg;
  p.pitch     = pitch/Deg;
  p.yawGoal   = yawGoal/Deg;
  p.pitchGoal = pitchGoal/Deg;
  p.error     = error;
  p.headYaw   = parts[0]/Deg;
  p.chestYaw  = parts[1]/Deg;
  p.waistYaw  = parts[2]/Deg;
  p.animYaw   = animYaw/Deg;
  p.animPitch = animPitch/Deg;
  p.animRoll  = animRoll/Deg;
  p.roll      = roll/Deg;
  p.steady    = steadyW;
  p.hipsYaw   = length(hips)>0.5f && length(npcForward)>0.5f ? yawBetween(npcForward,hips)/Deg : 0.f;
  p.head      = headPos;
  p.facing    = facing;
  p.target    = target;
  }
