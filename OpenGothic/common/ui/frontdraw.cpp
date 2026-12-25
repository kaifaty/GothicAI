#include "frontdraw.h"

#include <Tempest/Pixmap>

#include <algorithm>
#include <array>
#include <cmath>

#include "resources.h"

using namespace Tempest;

namespace {

Color rgb(int r, int g, int b, float a=1.f) {
  return Color(float(r)/255.f,float(g)/255.f,float(b)/255.f,a);
  }

Color alpha(const Color& c, float a) {
  return Color(c.r(),c.g(),c.b(),a);
  }

// `top` covers `under` by `k`
Color over(const Color& under, const Color& top, float k) {
  const float a = top.a()*std::clamp(k,0.f,1.f), b = under.a()*(1.f-a), sum = a+b;
  if(sum<=0.f)
    return alpha(top,0.f);
  return Color((top.r()*a+under.r()*b)/sum,(top.g()*a+under.g()*b)/sum,(top.b()*a+under.b()*b)/sum,sum);
  }

float mix(float a, float b, float t) { return a+(b-a)*t; }

}

const Color FrontDraw::Dark     = rgb( 12, 11, 10);
const Color FrontDraw::Panel    = rgb( 19, 17, 15,0.90f);
const Color FrontDraw::Slot     = rgb(  8,  7,  6,0.55f);
const Color FrontDraw::Line     = rgb(107, 93, 71);
const Color FrontDraw::LineLow  = rgb( 58, 51, 42);
const Color FrontDraw::LineHigh = rgb(185,160,116);
const Color FrontDraw::Text     = rgb(217,205,178);
const Color FrontDraw::TextDim  = rgb(151,138,114);
const Color FrontDraw::Gold     = rgb(200,168, 94);
const Color FrontDraw::Danger   = rgb(192, 86, 63);

int FrontDraw::px(float v) const {
  return int(std::lround(v*scl));
  }

Texture2d FrontDraw::draw(int w, int h, float sx, float sy, const Shape& shape) {
  Pixmap pm(uint32_t(std::max(1,w)),uint32_t(std::max(1,h)),TextureFormat::RGBA8);
  auto*  out = reinterpret_cast<uint8_t*>(pm.data());
  for(uint32_t y=0; y<pm.h(); ++y)
    for(uint32_t x=0; x<pm.w(); ++x) {
      const Color c = shape((float(x)+0.5f)/sx,(float(y)+0.5f)/sy);
      for(float v:{c.r(),c.g(),c.b(),c.a()})
        *out++ = uint8_t(std::lround(std::clamp(v,0.f,1.f)*255.f));
      }
  return Resources::loadTexturePm(pm);
  }

void FrontDraw::setScale(float s) {
  if(std::abs(s-scl)<0.001f)
    return;
  Resources::waitIdle(); // the frame before may still draw the old ones
  scl = s;
  const Color none(0,0,0,0);
  // how much a stroke `width` wide covers at `dist` from its middle
  auto stroke = [s](float dist, float width) { return (width*0.5f-dist)*s+0.5f; };

  constexpr int Ramp = 512;
  shadeTex = draw(Ramp,1,Ramp,1,[](float x, float) {
    const float t = std::clamp((x-0.24f)/0.28f,0.f,1.f);
    const float a = x<0.24f ? mix(0.9f,0.72f,x/0.24f) : 0.72f*(1.f-t*t*(3.f-2.f*t)); // no edge on a bright sky
    return alpha(Dark,a);
    });
  fadeTex = draw(Ramp,1,Ramp,1,[](float x, float) { return alpha(Line,1.f-x); });
  bandTex = draw(Ramp,1,Ramp,1,[](float x, float) { return alpha(LineHigh,0.14f*(1.f-std::abs(2.f*x-1.f))); });

  leafTex = draw(px(Leaf),px(Leaf),s,s,[&](float x, float y) {
    float d = 1e6f;
    for(const Vec2 c:{Vec2(7.f,3.6f),Vec2(10.4f,7.f),Vec2(7.f,10.4f),Vec2(3.6f,7.f)})
      d = std::min(d,std::abs(std::hypot(x-c.x,y-c.y)-2.4f));
    return over(none,LineHigh,stroke(d,1.f));
    });
  diamondTex = draw(px(16),px(16),s,s,[&](float x, float y) {
    return over(none,LineHigh,(7.f-std::abs(x-8.f)-std::abs(y-8.f))*0.707f*s+0.5f);
    });
  // a corner is cut by an arc, a second arc and a diamond stand inside
  cornerTex = draw(px(26),px(26),s,s,[&](float x, float y) {
    const float d    = std::hypot(x,y);
    const float body = std::clamp((d-10.5f)*s+0.5f,0.f,1.f);
    Color c = over(none,Panel,body);
    c = over(c,Line,(std::min(x,y)<1.f ? 1.f : 0.f)*body);
    c = over(c,Line,stroke(std::abs(d-15.5f),1.f));
    c = over(c,LineHigh,stroke(std::abs(d-10.5f),1.2f));
    return over(c,LineHigh,(2.5f-std::abs(x-15.5f)-std::abs(y-15.5f))*0.707f*s+0.5f);
    });
  // a pointed arch over the title
  std::array<Vec2,33> arch;
  for(size_t i=0; i<arch.size(); ++i) {
    const float t = float(i)/float(arch.size()-1), n = 1.f-t;
    arch[i] = {22.f*n*n+68.f*t*n+42.f*t*t, 21.5f*n*n+40.f*t*n+4.f*t*t};
    }
  finialTex = draw(px(84),px(22),s,s,[&](float x, float y) {
    const float mx = x>42.f ? 84.f-x : x;
    float dist = 1e6f, top = 1e6f;
    for(size_t i=1; i<arch.size(); ++i) {
      const Vec2  a = arch[i-1], ab = arch[i]-a, ap = Vec2(mx,y)-a;
      const float t = std::clamp((ap.x*ab.x+ap.y*ab.y)/std::max(1e-6f,ab.x*ab.x+ab.y*ab.y),0.f,1.f);
      dist = std::min(dist,(ap-ab*t).length());
      if(mx>=a.x && mx<=arch[i].x)
        top = a.y+ab.y*(mx-a.x)/std::max(1e-6f,ab.x);
      }
    Color c = over(none,Panel,(y-top)*s+0.5f);
    c = over(c,LineHigh,stroke(dist,1.f));
    c = over(c,LineHigh,(1.f-std::abs(x-42.f)/3.f-std::abs(y-14.5f)/4.5f)*2.5f*s+0.5f);
    return over(c,LineHigh,(1.f-std::hypot(mx-33.f,y-19.f))*s+0.5f);
    });
  // the sharp end of a button, the left one
  for(int i=0; i<2; ++i)
    endTex[i] = draw(px(10),px(ButtonHeight),s,s,[&](float x, float y) {
      const float half = ButtonHeight*0.5f, slope = std::hypot(half,10.f);
      const float in   = (x*half-std::abs(y-half)*10.f)/slope; // from the slanted side inwards
      const float side = std::min(in,half-std::abs(y-half));
      return over(over(none,i==0 ? Line : LineHigh,in*s+0.5f),rgb(25,23,20),(side-1.f)*s+0.5f);
      });
  }

void FrontDraw::fill(Painter& p, int x, int y, int w, int h, const Color& c) const {
  p.setBrush(Brush(c));
  p.drawRect(x,y,w,h);
  }

void FrontDraw::put(Painter& p, const Texture2d& t, const Rect& r, bool flipX, bool flipY) {
  const int w = int(t.w()), h = int(t.h());
  p.setBrush(Brush(t,Painter::Alpha,ClampMode::ClampToEdge));
  p.drawRect(r.x,r.y,r.w,r.h, flipX ? w : 0,flipY ? h : 0,flipX ? 0 : w,flipY ? 0 : h);
  }

void FrontDraw::shade(Painter& p, int w, int h) const {
  put(p,shadeTex,Rect(0,0,w,h));
  }

void FrontDraw::fade(Painter& p, int x, int y, int w, bool toRight) const {
  put(p,fadeTex,Rect(x,y,w,std::max(1,px(1))),!toRight);
  }

void FrontDraw::band(Painter& p, const Rect& r) const {
  put(p,bandTex,r);
  }

void FrontDraw::leaf(Painter& p, int x, int y) const {
  put(p,leafTex,Rect(x,y,int(leafTex.w()),int(leafTex.h())));
  }

void FrontDraw::diamond(Painter& p, int x, int y) const {
  const int w = int(diamondTex.w()), h = int(diamondTex.h());
  put(p,diamondTex,Rect(x-w/2,y-h/2,w,h));
  }

void FrontDraw::frame(Painter& p, const Rect& r, const Color& c) const {
  const int t = std::max(1,px(1));
  fill(p,r.x,      r.y,      r.w,t,      c);
  fill(p,r.x,      r.y+r.h-t,r.w,t,      c);
  fill(p,r.x,      r.y+t,    t,  r.h-2*t,c);
  fill(p,r.x+r.w-t,r.y+t,    t,  r.h-2*t,c);
  }

void FrontDraw::window(Painter& p, const Rect& r) const {
  const int c = int(cornerTex.w()), t = std::max(1,px(1));
  fill(p,r.x+c,    r.y,      r.w-2*c,r.h,    Panel);
  fill(p,r.x,      r.y+c,    c,      r.h-2*c,Panel);
  fill(p,r.x+r.w-c,r.y+c,    c,      r.h-2*c,Panel);
  fill(p,r.x+c,    r.y,      r.w-2*c,t,      Line);
  fill(p,r.x+c,    r.y+r.h-t,r.w-2*c,t,      Line);
  fill(p,r.x,      r.y+c,    t,      r.h-2*c,Line);
  fill(p,r.x+r.w-t,r.y+c,    t,      r.h-2*c,Line);
  for(int i=0; i<4; ++i) {
    const bool right = i%2==1, low = i/2==1;
    put(p,cornerTex,Rect(right ? r.x+r.w-c : r.x,low ? r.y+r.h-c : r.y,c,c),right,low);
    }
  const int fw = int(finialTex.w()), fh = int(finialTex.h());
  put(p,finialTex,Rect(r.x+(r.w-fw)/2,r.y-fh,fw,fh));
  }

void FrontDraw::divider(Painter& p, const Rect& w, int y) const {
  const int lw = int(leafTex.w()), mid = w.x+w.w/2, side = w.w/2-px(24)-lw/2-px(8), line = y+lw/2;
  fade(p,w.x+px(24),   line,side,false);
  fade(p,mid+lw/2+px(8),line,side,true);
  leaf(p,mid-lw/2,y);
  }

void FrontDraw::button(Painter& p, const Rect& r, bool chosen) const {
  const auto& end = endTex[chosen ? 1 : 0];
  const int   e   = int(end.w()), t = std::max(1,px(1));
  put(p,end,Rect(r.x,r.y,e,r.h));
  put(p,end,Rect(r.x+r.w-e,r.y,e,r.h),true);
  const Color& line = chosen ? LineHigh : Line;
  fill(p,r.x+e,r.y,r.w-2*e,r.h,rgb(25,23,20));
  fill(p,r.x+e,r.y,r.w-2*e,t,line);
  fill(p,r.x+e,r.y+r.h-t,r.w-2*e,t,line);
  }
