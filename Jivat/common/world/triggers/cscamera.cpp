#include "cscamera.h"
#include "world/objects/npc.h"

#include <Tempest/Log>
#include <cassert>
#include "camera.h"
#include "game/serialize.h"
#include "game/gamehost.h"
#include "gameservices.h"
#include "utils/dbgpainter.h"
#include "world/world.h"

using namespace Tempest;

Vec3 CsCamera::KeyFrame::position(float u) const {
  return ((c[0]*u + c[1])*u + c[2])*u + c[3];
  }

float CsCamera::KeyFrame::arcLength() const {
  float len  = 0;
  Vec3  prev = c[3];
  for(int i=1; i<=100; ++i) {
    Vec3 at = position(float(i)/100.f);
    len += (at-prev).length();
    prev = at;
    }
  return len;
  }


CsCamera::KbSpline::KbSpline(const std::vector<WorldEntities::SceneCamera::Frame>& frames, std::string_view vobName) {
  keyframe.reserve(frames.size());
  for(const auto& key : frames) {
    KeyFrame kF;
    kF.c[3]  = Vec3(key.position.x,key.position.y,key.position.z);
    kF.time  = key.time;
    kF.motionType = asset::CameraMotion(key.motion);
    if(kF.time<0) {
      Log::e("CsCamera: \"", vobName, "\" - negative frame duration");
      }
    keyframe.push_back(kF);
    }

  const size_t size = keyframe.size();
  for(size_t i=0; i+1<size; ++i) {
    auto& kF0 = i==0 ? keyframe[i+0] : keyframe[i-1];
    auto& kF1 = keyframe[i+0];
    auto& kF2 = keyframe[i+1];
    auto& kF3 = i+2==size ? kF2 : keyframe[i+2];

    auto& p0  = kF0.c[3];
    auto& p1  = kF1.c[3];
    auto& p2  = kF2.c[3];
    auto& p3  = kF3.c[3];

    float dt  = kF2.time-kF1.time;
    Vec3  dd  = (p2-p0) * dt/(kF2.time-kF0.time);
    Vec3  sd  = (p3-p1) * dt/(kF3.time-kF1.time);

    auto& kF  = keyframe[i];
    kF.c[0] =  2 * p1 - 2*p2 +   dd + sd;
    kF.c[1] = -3 * p1 + 3*p2 - 2*dd - sd;
    kF.c[2] = std::move(dd);
    }

  if(size<2)
    return;

  if(keyframe.front().time!=0) {
    Log::e("CsCamera: \"", vobName, "\" - invalid first frame");
    }
  }

Vec3 CsCamera::KbSpline::position(const uint64_t time) const {
  const float t = float(time)/1000.f;

  if(t>=keyframe.back().time) {
    // duration may be longer then keyframe sequence
    return keyframe.back().position(1.f);
    }

  //TODO: lower bound
  uint32_t n = 0;
  while(n+1<keyframe.size() && t>=keyframe[n+1].time) {
    ++n;
    }

  auto& kF0 = keyframe[n];
  auto& kF1 = keyframe[n+1];
  float u   = (t - kF0.time) / (kF1.time - kF0.time);

  const float k = 1.005f;
  if(kF0.motionType==asset::CameraMotion::SLOW && kF1.motionType!=asset::CameraMotion::SLOW) {
    // slow -> non-slow = accelerate
    u = std::pow(u, k);
    }
  else if(kF0.motionType!=asset::CameraMotion::SLOW && kF1.motionType==asset::CameraMotion::SLOW) {
    // non-slow -> slow = deccelerate
    u = std::pow(u, 1.f/k);
    }

  assert(0<=u && u<=1);
  return keyframe[n].position(u);
  }


CsCamera::CsCamera(const Placement& placement, const WorldEntities::SceneCamera& cam)
  :SignalReceiver(placement,true) {
  if(cam.positions.empty() || cam.duration<=0) return;
  duration      = uint64_t(cam.duration*1000.f);
  delay         = uint64_t(std::max(0.f,cam.delay)*1000.f);
  autoUntrigger = cam.untrigger;
  playerMovable = cam.movable;
  posSpline     = KbSpline(cam.positions,cam.name);
  targetSpline  = KbSpline(cam.targets,cam.name);
  }

void CsCamera::save(Serialize& fout) const {
  SignalReceiver::save(fout);
  fout.write(timeTrigger);
  }

void CsCamera::load(Serialize& fin) {
  SignalReceiver::load(fin);
  fin.read(timeTrigger);
  if(hasTicksEnabled()) owner.setCurrentCs(this);
  else if(owner.currentCs()==this) owner.setCurrentCs(nullptr);
  }

bool CsCamera::isPlayerMovable() const {
  return playerMovable;
  }

void CsCamera::debugDraw(DbgPainter& p) const {
  static bool dbg = false;
  if(!dbg)
    return;

  if(posSpline.size()<=1)
    return;

  auto at = posSpline.keyframe[0].position(0);
  for(size_t i=1; i<posSpline.size(); ++i) {
    auto& k   = posSpline.keyframe[i];
    p.setPen(Color(0,0,1));
    for(size_t r=0; r<100; ++r) {
      auto  pos = k.position(float(r)/100.f);
      p.drawLine(at, pos);
      at = pos;
      }

    auto  pt = k.position(0);
    float l  = 30;
    p.setPen(Color(1,0,1));
    p.drawLine(pt-Vec3(l,0,0),pt+Vec3(l,0,0));
    p.drawLine(pt-Vec3(0,l,0),pt+Vec3(0,l,0));
    p.drawLine(pt-Vec3(0,0,l),pt+Vec3(0,0,l));
    }
  }

void CsCamera::onTrigger(const TriggerEvent& evt) {
  if(hasTicksEnabled() || posSpline.size()==0)
    return;

  if(auto cs = owner.currentCs())
    cs->onUntrigger(evt);

  timeTrigger = owner.tickCount();
  owner.setCurrentCs(this);
  enableTicks();

  auto* camera = GameHost::inst().sessionCamera(owner.gameSession());
  if(camera!=nullptr && !camera->isCutscene()) {
    auto cPos = position();
    camera->setMode(Camera::Mode::Cutscene);
    camera->setPosition(cPos);
    camera->setAngles(spin(cPos));
    }
  }

void CsCamera::onUntrigger(const TriggerEvent& evt) {
  if(!hasTicksEnabled())
    return;
  disableTicks();

  if(owner.currentCs()!=this)
    return;

  owner.setCurrentCs(nullptr);

  if(auto* camera = GameHost::inst().sessionCamera(owner.gameSession())) {
    camera->setMode(Camera::Mode::Normal);
    if(auto pl = owner.player()) {
      camera->reset(pl);
      } else {
      camera->setMarvinMode(Camera::M_Free);
      }
    }

  if(GameHost::inst().isBenchmarkMode())
    GameHost::inst().notifyBenchmarkFinished();
  }

void CsCamera::tick(uint64_t /*dt*/) {
  const uint64_t time = owner.tickCount() - timeTrigger;
  if(time>duration+delay && (autoUntrigger || vobName=="TIMEDEMO")) {
    TriggerEvent e("","",TriggerEvent::T_Untrigger);
    onUntrigger(e);
    return;
    }

  if(time>duration)
    return;

  auto* camera = GameHost::inst().sessionCamera(owner.gameSession());
  if(camera!=nullptr && camera->isCutscene()) {
    auto cPos = position();
    camera->setPosition(cPos);
    camera->setAngles(spin(cPos));
    }
  }

Vec3 CsCamera::position() {
  Vec3 pos;
  if(posSpline.size()==1) {
    pos = posSpline.keyframe[0].c[3];
    } else {
    const uint64_t time = std::min(owner.tickCount() - timeTrigger, duration);
    pos = posSpline.position(time);
    }
  return pos;
  }

PointF CsCamera::spin(Tempest::Vec3& d) {
  if(targetSpline.size()==0) {
    if(auto* cam = GameServices::inst().camera())
      d = d - cam->originLwc();
    }
  else if(targetSpline.size()==1)
    d = targetSpline.keyframe[0].c[3] - d;
  else if(targetSpline.size()>1) {
    const uint64_t time = std::min(owner.tickCount() - timeTrigger, duration);
    d = targetSpline.position(time) - d;
    }

  float k     = 180.f/float(M_PI);
  float spinX = k * std::asin(d.y/d.length());
  float spinY = 0;
  if(d.x!=0.f || d.z!=0.f)
    spinY = k * std::atan2(d.z,d.x);

  return {-spinX, spinY};
  }
