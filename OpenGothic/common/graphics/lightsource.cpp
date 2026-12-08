#include "lightsource.h"

#include <cstring>

#include <Tempest/Log>

using namespace Tempest;

static Vec3 toVec3(uint32_t v) {
  uint8_t cl[4];
  std::memcpy(cl,&v,4);
  return Vec3(cl[0]/255.f,cl[1]/255.f,cl[2]/255.f);
  }

LightSource::LightSource() {
  }

void LightSource::setDir(const Tempest::Vec3& d) {
  float l = d.length();
  if(l>0){
    ldir = d/l;
    } else {
    ldir = Vec3();
    }
  }

void LightSource::setDir(float x, float y, float z) {
  setDir({x,y,z});
  }

void LightSource::setColor(const Vec3& cl) {
  clr                = cl;
  curClr             = clr;
  colorAniListFpsInv = 0;
  colorAniInvFpsF    = 0.f;
  }

void LightSource::setColor(const std::vector<uint32_t>& arr, float fps, bool smooth) {
  colorSmooth = smooth;
  if(arr.size()==1) {
    setColor(toVec3(arr[0]));
    colorAniListFpsInv = 0;
    colorAniInvFpsF    = 0.f;
    return;
    }

  colorAniList.resize(arr.size());
  for(size_t i=0; i<arr.size(); ++i)
    colorAniList[i] = toVec3(arr[i]);
  colorAniListFpsInv = arr.size()>0 ? uint64_t(1000.0/fps) : 0;
  colorAniInvFpsF    = colorAniListFpsInv!=0 ? (1.f/float(colorAniListFpsInv)) : 0.f;
  }

void LightSource::setColor(const std::vector<asset::Color>& arr, float fps, bool smooth) {
  colorSmooth = smooth;
  if(arr.size()==1) {
    setColor({static_cast<float>(arr[0].r)/255.f, static_cast<float>(arr[0].g)/255.f, static_cast<float>(arr[0].b)/255.f});
    colorAniListFpsInv = 0;
    colorAniInvFpsF    = 0.f;
    return;
    }

  colorAniList.resize(arr.size());
  for(size_t i=0; i<arr.size(); ++i)
    colorAniList[i] = {static_cast<float>(arr[i].r)/255.f, static_cast<float>(arr[i].g)/255.f, static_cast<float>(arr[i].b)/255.f};
  colorAniListFpsInv = !arr.empty() ? uint64_t(1000.0/fps) : 0;
  colorAniInvFpsF    = colorAniListFpsInv!=0 ? (1.f/float(colorAniListFpsInv)) : 0.f;
  }

void LightSource::setColor(const std::vector<Vec3>& arr, float fps, bool smooth) {
  colorSmooth = smooth;
  if(arr.size()==0) {
    setColor(Vec3());
    colorAniListFpsInv = 0;
    colorAniInvFpsF    = 0.f;
    return;
    }
  if(arr.size()==1) {
    setColor(arr[0]);
    colorAniListFpsInv = 0;
    colorAniInvFpsF    = 0.f;
    return;
    }
  colorAniList       = arr;
  colorAniListFpsInv = arr.size()>0 ? uint64_t(1000.0/fps) : 0;
  colorAniInvFpsF    = colorAniListFpsInv!=0 ? (1.f/float(colorAniListFpsInv)) : 0.f;
  }

void LightSource::setRange(float r) {
  rgn             = r;
  curRgn          = rgn;
  rangeAniFPSInv  = 0;
  rangeAniInvFpsF = 0.f;
  }

void LightSource::setRange(const std::vector<float>& arr, float base, float fps, bool smooth) {
  rangeSmooth = smooth;
  if(arr.size()==1) {
    setRange(arr[0]*base);
    return;
    }
  rangeAniScale  = arr;
  for(auto& i:rangeAniScale)
    i*=base;

  rangeAniFPSInv  = arr.size() > 0 ? uint64_t(1000.0/fps) : 0;
  rangeAniInvFpsF = rangeAniFPSInv!=0 ? (1.f/float(rangeAniFPSInv)) : 0.f;
  if(rangeAniScale.size()>0) {
    rgn = rangeAniScale[0];
    for(auto i:rangeAniScale)
      rgn = std::max(rgn,i);
    }
  }

void LightSource::setEnabled(bool e) {
  enable = e;
  }

void LightSource::setFlicker(const PfxMotion::Flicker& f, float jitterCm, float swayHz) {
  flicker         = f;
  flickerJitterCm = jitterCm;
  flickerSwayHz   = swayHz;
  curPos          = pos;
  }

void LightSource::update(uint64_t time) {
  const uint64_t worldTime = time;
  if(timeOff<time)
    time -= timeOff; else
    time  = 0;

  if(rangeAniFPSInv==0) {
    curRgn = rgn;
    } else {
    const size_t n     = rangeAniScale.size();
    const size_t frame = size_t(time/rangeAniFPSInv);
    const size_t i0    = keysOnce ? std::min(frame, n-1) : (frame % n);
    if(!rangeSmooth) {
      curRgn = rangeAniScale[i0];
      } else {
      const float  a  = float(time - uint64_t(frame)*rangeAniFPSInv)*rangeAniInvFpsF;
      const size_t i1 = keysOnce ? std::min(frame+1, n-1) : ((i0+1)==n ? 0 : i0+1);
      const float  r0 = rangeAniScale[i0];
      const float  r1 = rangeAniScale[i1];
      curRgn = r0+(r1-r0)*a;
      }
    }

  if(colorAniListFpsInv==0) {
    curClr = clr;
    } else {
    const size_t n     = colorAniList.size();
    const size_t frame = size_t(time/colorAniListFpsInv);
    const size_t i0    = keysOnce ? std::min(frame, n-1) : (frame % n);
    if(!colorSmooth) {
      curClr = colorAniList[i0];
      } else {
      const float  a  = float(time - uint64_t(frame)*colorAniListFpsInv)*colorAniInvFpsF;
      const size_t i1 = keysOnce ? std::min(frame+1, n-1) : ((i0+1)==n ? 0 : i0+1);
      const Vec3& cl0 = colorAniList[i0];
      const Vec3& cl1 = colorAniList[i1];
      curClr = cl0+(cl1-cl0)*a;
      }
    }

  if(flicker.active()) {
    // the world time, without the light's offset: the emitter's particles read the same tick (pfxbucket.cpp)
    const float s = PfxMotion::flicker(flicker, worldTime);
    curFlickerScale = s;
    curClr = clr*s;
    curPos = pos + PfxMotion::jitter(flicker, worldTime, flickerJitterCm, flickerSwayHz);
    if(PfxMotion::logEnabled())
      Tempest::Log::i("flicker light seed=", flicker.seed, " t=", worldTime, " s=", s);
    }
  }

float LightSource::currentSourceSize() const {
  if(!isDynamic() || baseSourceSize<=0.f)
    return baseSourceSize;
  float energy = 1.f;
  if(flicker.active()) {
    energy = curFlickerScale;
    } else if(rangeAniFPSInv!=0 && rgn>1e-3f) {
    // rangeAniScale stores max-normalized ranges in cm; center typical flame oscillation around ~0.85 * max
    energy = (curRgn / rgn) / 0.85f;
    } else if(colorAniListFpsInv!=0) {
    const float baseLum = std::max({clr.x, clr.y, clr.z, 1e-3f});
    const float curLum  = std::max({curClr.x, curClr.y, curClr.z});
    energy = curLum / baseLum;
    }
  const float scale = std::clamp(0.65f + 0.35f * energy, 0.72f, 1.38f);
  return baseSourceSize * scale;
  }

bool LightSource::isDynamic() const {
  return rangeAniFPSInv!=0 || colorAniListFpsInv!=0 || flicker.active();
  }

bool LightSource::isEnabled() const {
  return enable;
  }

void LightSource::setTimeOffset(uint64_t t) {
  timeOff = t;
  }

uint64_t LightSource::effectPrefferedTime() const {
  uint64_t t0 = colorAniList .size()*colorAniListFpsInv;
  uint64_t t1 = rangeAniScale.size()*rangeAniFPSInv;
  return std::max(t0,t1);
  }

void LightSource::setDebugName(std::string_view hint) {
#ifndef NDEBUG
  dbgHint = hint;
#else
  (void)hint;
#endif
  }

std::string_view LightSource::debugName() const {
#ifndef NDEBUG
  return dbgHint;
#else
  return "";
#endif
  }
