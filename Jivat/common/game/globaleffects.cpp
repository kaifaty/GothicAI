#include "globaleffects.h"

#include <Tempest/Log>
#include <Tempest/Pixmap>
#include <algorithm>
#include <cmath>

#include "resources.h"

#include "world/objects/globalfx.h"
#include "world/world.h"
#include "graphics/visualfx.h"

using namespace Tempest;

GlobalEffects::GlobalEffects(World& owner):owner(owner) {
  /*
  std::string argv[] = {"1000", "5", "5 5 5"};
  auto g = startEffect("earthquake.eqk", 0, argv, 3);
  auto h = g.h;
  g = GlobalFx();
  h->timeUntil = uint64_t(-1);
  */
  }

void GlobalEffects::tick(uint64_t dt) {
  tick(dt,timeEff);
  tick(dt,scrEff);
  tick(dt,morphEff);
  tick(dt,quakeEff);
  }

template<class T>
void GlobalEffects::tick(uint64_t /*dt*/, std::vector<T>& eff) {
  uint64_t time = owner.tickCount();
  for(size_t i=0; i<eff.size(); ) {
    if(eff[i]->timeUntil<time) {
      eff.erase(eff.begin()+int(i));
      } else {
      ++i;
      }
    }
  }

void GlobalEffects::scaleTime(uint64_t& dt) {
  for(auto& pi:timeEff) {
    auto& i = *pi;
    dt            = dt*i.mul + i.timeWrldRem;
    i.timeWrldRem = dt%i.div;
    dt /=i.div;
    }
  }

static float generator(uint64_t dt, uint64_t period) {
  if(period<=0)
    return 0;
  float a0 = float((dt+period/2)%period)/float(period); //[0..1]
  a0 = a0*2.f-1.f;
  return a0;
  }

void GlobalEffects::morph(Tempest::Matrix4x4& proj) {
  for(auto& pi:morphEff) {
    auto& i = *pi;
    float x = i.amplitude*0.075f;
    float y = i.amplitude*0.075f;

    uint64_t time = owner.tickCount()-i.timeStart;
    // a0 = std::sin(float(2*a0*M_PI));

    float a0 = generator(time,5000);
    float a1 = generator(time,9000);
    a0 = std::sin(a0*float(M_PI));
    a1 = std::sin(a1*float(M_PI));

    proj.scale(1.f+a0*x,1.f-a0*y,1.f);
    proj.scale(1.f+a1*x,1.f+a1*y,1.f);
    }
  }

void GlobalEffects::shake(Vec3& origin) {
  for(auto& pi:quakeEff) {
    auto& i = *pi;

    uint64_t time = owner.tickCount()-i.timeStart;
    if(i.tLast+uint64_t(10) >= time)
      continue;
    i.tLast = time;

    Vec3 off;
    off.x = float(std::rand()%1000)/1000.f;
    off.y = float(std::rand()%1000)/1000.f;
    off.z = float(std::rand()%1000)/1000.f;

    // more interesting curve
    float a = generator(time, i.timeLoop);
    a = std::sin(a*float(M_PI))*0.5f + 0.5f;
    a = a*0.75f+0.25f;

    i.last = i.off*(off*2.f - 1.f)*a;
    origin = i.last;
    }
  }

namespace {
// Bake a soft spiral once. Two counter-rotating layers keep animating even
// while the world has no playable camera. No game RNG or asset reads.
Texture2d portalLight() {
  constexpr int extent=192;
  Pixmap pm(extent,extent,TextureFormat::RGBA8);
  auto* dst=reinterpret_cast<uint8_t*>(pm.data());
  for(int y=0;y<extent;++y)
    for(int x=0;x<extent;++x) {
      const float u=(float(x)+0.5f)*(2.f/extent)-1.f;
      const float v=(float(y)+0.5f)*(2.f/extent)-1.f;
      const float r=std::sqrt(u*u+v*v);
      const float a=std::atan2(v,u)+2.6f*r;
      const float w=std::sin(5*a+2.6f*std::sin(3*a+9*r)+std::cos(12*a-6*r));
      const float filaments=0.5f+0.5f*std::cos(23*a+3*w-5*r);
      const float mist=0.42f+0.19f*w+0.09f*filaments+0.16f*std::sin(2*a+13*r);
      const float light=std::clamp(mist*(1.f-r)+0.87f*std::exp(-13.f*r),0.f,1.f);
      *dst++=uint8_t(255*light*light);
      *dst++=uint8_t(255*light);
      *dst++=uint8_t(255*std::sqrt(light));
      *dst++=255;
      }
  return Resources::loadTexturePm(pm);
  }
}

void GlobalEffects::scrBlend(Tempest::Painter& p, const Tempest::Rect& rect) {
  const auto frameTime=owner.tickCount();
  if(owner.teleporting())
    lastTransitFrame=frameTime;
  if(owner.teleporting() || (lastTransitFrame && frameTime-lastTransitFrame<180)) {
    if(transitLight.isEmpty())
      transitLight=portalLight();
    const float fade=owner.teleporting() ? 1.f : 1.f-float(frameTime-lastTransitFrame)/180.f;
    const float t=float(frameTime%60000)*0.001f;
    const float cx=0.5f*float(rect.w),cy=0.5f*float(rect.h);
    const float radius=std::hypot(cx,cy);
    p.pushState();
    p.setBrush(Color(0.021f,0.015f,0.066f,fade));
    p.drawRect(rect);
    p.translate(rect.w/2,rect.h/2);
    for(int layer=0;layer<2;++layer) {
      p.pushState();
      p.rotate(t*(layer==0 ? 36.f : -24.f));
      const float r=radius*(1.15f+0.15f*std::cos(3.14159265f*t+float(layer)));
      const auto tint=layer==0 ? Color(0.75f,0.94f,1.f,fade) : Color(0.84f,0.56f,0.94f,0.76f*fade);
      p.setBrush(Brush(transitLight,tint,Painter::Add));
      p.drawRect(-r,-r,2*r,2*r,0.f,0.f,float(transitLight.w()),float(transitLight.h()));
      p.popState();
      }
    p.popState();
    if(owner.teleporting())
      return;
    }
  for(auto& pi:scrEff) {
    auto&    i  = *pi;
    auto     cl = i.cl;
    if(i.inout>0) {
      uint64_t now = owner.tickCount();
      float    a0  = std::min(1.f, (float(now-i.timeStart)/1000.f)/i.inout);
      float    a1  = std::min(1.f, (float(i.timeUntil-now)/1000.f)/i.inout);
      float    a   = std::min(a0,a1);
      cl.set(cl.r(),cl.g(),cl.b(),cl.a()*a);
      }
    if(i.frames.size()==0) {
      p.setBrush(Tempest::Brush(cl,Tempest::Painter::Alpha));
      } else {
      uint64_t dt = owner.tickCount()-i.timeStart;
      size_t   frame = size_t(i.fps*dt)/1000;
      if(i.fps>0)
        frame%=i.fps;
      p.setBrush(Tempest::Brush(*i.frames[frame],Tempest::Color(1,1,1,cl.a()),Tempest::Painter::Alpha));
      }
    p.drawRect(rect.x,rect.y,rect.w,rect.h,0,0,p.brush().w(),p.brush().h());
    }
  }

GlobalFx GlobalEffects::startEffect(std::string_view what, uint64_t len, const std::string* argv, size_t argc) {
  auto     ret = create(what,argv,argc);
  auto&    eff = *ret.h;
  if(len==0)
    eff.timeUntil = uint64_t(-1); else
    eff.timeUntil = owner.tickCount()+len;
  eff.timeStart = owner.tickCount();
  eff.timeLen   = len==0 ? uint64_t(-1) : len;
  return ret;
  }

void GlobalEffects::stopEffect(const VisualFx& vfx) {
  auto& what = vfx.visName_S;
  if(what=="time.slw")
    timeEff.clear();
  if(what=="screenblend.scx")
    scrEff.clear();
  if(what=="morph.fov")
    morphEff.clear();
  if(what=="earthquake.eqk")
    quakeEff.clear();
  }

GlobalFx GlobalEffects::create(std::string_view what, const std::string* argv, size_t argc) {
  if(what=="time.slw")
    return addSlowTime(argv,argc);
  if(what=="screenblend.scx")
    return addScreenBlend(argv,argc);
  if(what=="morph.fov")
    return addMorphFov(argv,argc);
  if(what=="earthquake.eqk")
    return addEarthQuake(argv,argc);
  return GlobalFx();
  }

GlobalFx GlobalEffects::addSlowTime(const std::string* argv, size_t argc) {
  double val[2] = {1,1};
  for(size_t i=0; i<argc && i<2; ++i) {
    try {
      val[i] = std::stof(argv[i]);
      }
    catch(...) {
      Log::e("invalid time.slw parameter [",i,"]: \"", argv[i], "\"");
      }
    }
  uint64_t v[2] = {};
  for(int i=0; i<2; ++i)
    v[i] = uint64_t(val[i]*1000);
  // todo: separated time-scale
  SlowTime s;
  s.mul = v[0];
  s.div = 1000;
  timeEff.emplace_back(std::make_shared<SlowTime>(s));
  return GlobalFx(timeEff.back());
  }

GlobalFx GlobalEffects::addScreenBlend(const std::string* argv, size_t argc) {
  ScreenBlend sc;

  if(0<argc) try {
    sc.loop   = float(std::stof(argv[0]));
    }
  catch(...) {
    Log::e("invalid screenblend.scx parameter [0]: \"", argv[0], "\"");
    }

  if(1<argc) {
    sc.cl     = parseColor(argv[1]);
    }

  if(2<argc) try {
    sc.inout  = float(std::stof(argv[2]));
    }
  catch(...){
    Log::e("invalid screenblend.scx parameter [2]: \"", argv[2], "\"");
    }

  if(3<argc) {
    sc.frames = Resources::loadTextureAnim(argv[3]);
    }

  if(4<argc) try {
    sc.fps    = size_t(std::stoi(argv[4]));
    }
  catch(...) {
    Log::e("invalid screen-blend parameter [4]: \"", argv[4], "\"");
    }

  sc.timeLoop = uint64_t(sc.loop*1000.f);

  scrEff.emplace_back(std::make_shared<ScreenBlend>(sc));
  return GlobalFx(scrEff.back());
  }

GlobalFx GlobalEffects::addMorphFov(const std::string* argv, size_t argc) {
  double val[4] = {0,0,0,0};
  for(size_t i=0; i<argc && i<4; ++i) {
    val[i] = std::stof(argv[i]);
    }
  Morph m;
  m.amplitude = float(val[0]);
  m.speed     = float(val[1]);
  m.baseX     = float(val[2]);
  m.baseY     = float(val[3]);

  morphEff.emplace_back(std::make_shared<Morph>(m));
  return GlobalFx(morphEff.back());
  }

GlobalFx GlobalEffects::addEarthQuake(const std::string* argv, size_t argc) {
  // https://worldofplayers.ru/threads/39160/
  if(argc<3)
    return GlobalFx();

  Quake q;
  q.arg0 = std::stof(argv[0]);
  q.loop = std::stof(argv[1]);
  q.off  = parseVec3(argv[2]);

  q.timeLoop = uint64_t(q.loop * 1000.f);

  quakeEff.emplace_back(std::make_shared<Quake>(q));
  return GlobalFx(quakeEff.back());
  }

Tempest::Color GlobalEffects::parseColor(std::string_view sv) {
  auto  s    = std::string(sv);
  auto  str  = s.data();

  float v[4] = {};
  for(int i=0;i<4;++i) {
    char* next=nullptr;
    v[i] = std::strtof(str,&next)/255.f;
    if(str==next)
      if(i==1) {
        return Tempest::Color(v[0],v[0],v[0],1.f);
      if(i==2)
        return Tempest::Color(v[0],v[1],0.f,1.f);
      if(i==3)
        return Tempest::Color(v[0],v[1],v[2],1.f);
      }
    str = next;
    }
  return Tempest::Color(v[0],v[1],v[2],v[3]);
  }

Vec3 GlobalEffects::parseVec3(std::string_view sv) {
  auto  s    = std::string(sv);
  auto  str  = s.data();

  float v[3] = {};
  for(int i=0;i<3;++i) {
    char* next = nullptr;
    v[i] = std::strtof(str,&next);
    if(str==next)
      if(i==1) {
        return Tempest::Vec3(v[0],v[0],v[0]);
      if(i==2)
        return Tempest::Vec3(v[0],v[1],0.f);
      if(i==3)
        return Tempest::Vec3(v[0],v[1],v[2]);
      }
    str = next;
    }
  return Tempest::Vec3(v[0],v[1],v[2]);
  }

void GlobalEffects::Effect::stop() {
  timeUntil = 0;
  }
