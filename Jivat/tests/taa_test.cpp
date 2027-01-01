// TAA by the camera (graphics/taa): the jitter sequence, the reprojection of the history and the camera jump
// rule. CPU only: no device, no game data.
#include "graphics/taa.h"
#include "graphics/dynamicscale.h"
#include "graphics/specularaa.h"
#include "graphics/tonemapping.h"
#include "graphics/grading.h"
#include "graphics/dof.h"
#include "graphics/motionblur.h"
#include "graphics/skinsss.h"
#include "graphics/wetness.h"
#include "graphics/parallax.h"
#include "graphics/volumetriclights.h"
#include "graphics/volumetricclouds.h"
#include "asset/worldmesh.h"
#include "graphics/watermap.h"
#include "graphics/watershore.h"
#include "graphics/landscapeblend.h"
#include "import/landscapematerial.h"
#include "graphics/foliageauto.h"
#include "graphics/foliagetree.h"
#include "graphics/windowauto.h"
#include "graphics/hearthfire.h"
#include "graphics/lightsource.h"
#include "graphics/waterfalls.h"
#include "graphics/riverflow.h"
#include "graphics/aquaticflora.h"
#include "graphics/aquaticfield.h"
#include "graphics/forestfield.h"
#include "graphics/reflections.h"
#include "graphics/rendergraph.h"
#include "graphics/vsmlampshadow.h"
#include "../lib/Tempest/Engine/gapi/deviceallocator.h"

#include <Tempest/Device>
#include <Tempest/Matrix4x4>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

using namespace Tempest;

namespace {
size_t assertions = 0;

void require(bool condition, const std::string& message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(message);
  }

constexpr uint32_t Width  = 3840;
constexpr uint32_t Height = 2160;

// the camera's matrices as Camera::mkView builds them
Matrix4x4 mkViewLwc(const Vec3& spin) {
  auto view = Matrix4x4::mkIdentity();
  view.scale(-1,-1,-1);
  auto rot = Matrix4x4::mkIdentity();
  rot.rotateOX(spin.x);
  rot.rotateOY(spin.y);
  rot.rotateOZ(spin.z);
  rot.rotateOY(90);
  view.mul(rot);
  return view;
  }

Taa::View mkView(const Vec3& origin, const Vec3& spin) {
  Taa::View v;
  v.proj.perspective(67.5f, float(Width)/float(Height), 10.f, 100000.f);
  v.viewLwc = mkViewLwc(spin);
  v.origin  = origin;
  return v;
  }

Vec4 apply(const Matrix4x4& m, const Vec4& v) {
  Vec4 r = v;
  m.project(r);
  return r;
  }

// NDC difference in pixels of the target
float pixels(float ax, float ay, float bx, float by) {
  const float dx = (ax-bx)*0.5f*float(Width);
  const float dy = (ay-by)*0.5f*float(Height);
  return std::sqrt(dx*dx + dy*dy);
  }

void jitterSequence() {
  float    sx = 0, sy = 0;
  Vec2     seen[Taa::Phases];
  for(uint32_t i=0; i<Taa::Phases; ++i) {
    const Vec2 j = Taa::jitterPx(i);
    require(std::abs(j.x)<=0.5f && std::abs(j.y)<=0.5f, "jitter beyond half a pixel at phase " + std::to_string(i));
    for(uint32_t k=0; k<i; ++k)
      require(seen[k].x!=j.x || seen[k].y!=j.y, "jitter phase repeats within 8 frames");
    seen[i] = j;
    sx += j.x;
    sy += j.y;
    }
  sx /= float(Taa::Phases);
  sy /= float(Taa::Phases);
  require(std::abs(sx)<0.06f && std::abs(sy)<0.06f, "jitter mean is not about zero");
  // the sequence repeats after 8 frames
  for(uint32_t i=0; i<Taa::Phases; ++i) {
    const Vec2 a = Taa::jitterPx(i), b = Taa::jitterPx(i+Taa::Phases);
    require(a.x==b.x && a.y==b.y, "jitter is not 8 phases");
    }
  // the matrix moves the picture by the offset in pixels
  const Vec2 px  = Taa::jitterPx(3);
  const auto jm  = Taa::jitterMatrix(px, Width, Height);
  const Vec4 c   = apply(jm, Vec4(0.25f, -0.4f, 0.5f, 2.f));
  const float dx = (c.x/c.w - 0.125f)*0.5f*float(Width);
  const float dy = (c.y/c.w + 0.2f  )*0.5f*float(Height);
  require(std::abs(dx-px.x)<1e-3f && std::abs(dy-px.y)<1e-3f, "jitter matrix does not move by the offset");
  std::printf("jitter mean %.4f %.4f px\n", double(sx), double(sy));
  }

void staticCamera() {
  // a camera that stands still: no offset of the history, also far from the world origin
  const Vec3 origins[] = {Vec3(0,0,0), Vec3(-1200,300,800), Vec3(120000,4000,-95000), Vec3(-250000,-8000,310000)};
  float worst = 0;
  for(const Vec3& o:origins) {
    const auto view = mkView(o, Vec3(12,137,0));
    for(uint32_t f=0; f<Taa::Phases; ++f) {
      const auto j = Taa::jitterMatrix(Taa::jitterPx(f), Width, Height);
      const auto m = Taa::reprojection(view, view, j);
      for(float y=-1; y<=1.001f; y+=0.25f)
        for(float x=-1; x<=1.001f; x+=0.25f)
          for(float z:{0.5f, 0.99f, 0.99999f, 1.f}) {
            const Vec4 p = apply(m, Vec4(x,y,z,1));
            require(p.w>0, "static reprojection behind the camera");
            worst = std::max(worst, pixels(p.x/p.w, p.y/p.w, x, y));
            }
      }
    }
  require(worst<1e-3f, "static camera moves the history by " + std::to_string(worst) + " px");
  std::printf("static camera: worst offset %.6f px\n", double(worst));
  }

void movingCamera() {
  // a point at a known place: the reprojection finds it where the previous camera saw it
  const Vec3 prevOrigin = Vec3(120000,4000,-95000);
  const Vec3 curOrigin  = prevOrigin + Vec3(31,-4,17);
  const auto prev = mkView(prevOrigin, Vec3(12,137,0));
  const auto cur  = mkView(curOrigin,  Vec3(13,139.5f,0));
  const auto j    = Taa::jitterMatrix(Taa::jitterPx(5), Width, Height);
  const auto m    = Taa::reprojection(cur, prev, j);

  auto jvp = [&](const Taa::View& v) {
    auto r = j;
    r.mul(v.proj);
    r.mul(v.viewLwc);
    return r;
    };
  const auto curVp  = jvp(cur);
  const auto prevVp = jvp(prev);
  const Vec3 delta  = Vec3(31,-4,17); // curOrigin-prevOrigin, exact

  float worst = 0;
  int   tested = 0;
  for(float a=-60; a<=60; a+=15)
    for(float b=-30; b<=30; b+=15)
      for(float d:{150.f, 900.f, 7000.f, 60000.f}) {
        // relative to the current camera, in front of it
        const auto  rot = mkViewLwc(Vec3(13,139.5f,0));
        auto        inv = rot;
        inv.inverse();
        const float ra = a*float(M_PI)/180.f, rb = b*float(M_PI)/180.f;
        Vec3 dirView = Vec3(std::sin(ra)*std::cos(rb), std::sin(rb), std::cos(ra)*std::cos(rb));
        Vec4 pv = Vec4(dirView.x*d, dirView.y*d, dirView.z*d, 1);
        // the view looks along -z or +z: take whichever side lands in front of the projection
        Vec4 c  = apply(cur.proj, pv);
        if(c.w<=0) {
          pv = Vec4(-pv.x, -pv.y, -pv.z, 1);
          c  = apply(cur.proj, pv);
          }
        const Vec4 lwc   = apply(inv, pv);
        const Vec4 cClip = apply(curVp, lwc);
        const Vec3 ndc   = Vec3(cClip.x/cClip.w, cClip.y/cClip.w, cClip.z/cClip.w);
        if(std::abs(ndc.x)>1 || std::abs(ndc.y)>1)
          continue;
        const Vec4 pLwc  = Vec4(lwc.x+delta.x, lwc.y+delta.y, lwc.z+delta.z, 1);
        const Vec4 pClip = apply(prevVp, pLwc);
        const Vec4 r     = apply(m, Vec4(ndc.x, ndc.y, ndc.z, 1));
        require(r.w>0, "moving reprojection behind the camera");
        worst = std::max(worst, pixels(r.x/r.w, r.y/r.w, pClip.x/pClip.w, pClip.y/pClip.w));
        ++tested;
        }
  require(tested>50, "too few points in view: " + std::to_string(tested));
  require(worst<0.05f, "moving camera reprojects off by " + std::to_string(worst) + " px");
  std::printf("moving camera: %d points, worst error %.4f px\n", tested, double(worst));
  }

// Motion vectors of objects (graphics plan 1b): the residual against the direct projection of p and p+d
void motionResidual() {
  const Vec3 prevOrigin = Vec3(120000,4000,-95000);
  const Vec3 move       = Vec3(31,-4,17);
  const auto prev = mkView(prevOrigin,      Vec3(12,137,0));
  const auto cur  = mkView(prevOrigin+move, Vec3(13,139.5f,0));
  const auto rot  = mkViewLwc(Vec3(13,139.5f,0));
  auto       inv  = rot;
  inv.inverse();

  // the camera's NDC of a world point given relative to the current camera, in double through the lwc chain
  auto ndcOf = [](const Taa::View& v, const Matrix4x4& j, const Vec3& rel) {
    auto m = j;
    m.mul(v.proj);
    m.mul(v.viewLwc);
    const Vec4 c = apply(m, Vec4(rel.x, rel.y, rel.z, 1));
    return Vec4(c.x/c.w, c.y/c.w, c.z/c.w, c.w);
    };

  const Vec3 ds[] = {Vec3(0,0,0), Vec3(3,0,0), Vec3(0,-2.5f,1), Vec3(-6,1,4), Vec3(0,0,12)};
  float worst = 0, worstJitter = 0, zeroWorst = 0;
  int   tested = 0;
  for(bool jittered:{false, true}) {
    const auto j  = jittered ? Taa::jitterMatrix(Taa::jitterPx(5), Width, Height) : Matrix4x4::mkIdentity();
    const auto mc = Taa::motionCamera(cur, prev, true, j);
    auto curVp = j;
    curVp.mul(cur.proj);
    curVp.mul(cur.viewLwc);
    for(float a=-50; a<=50; a+=25)
      for(float b=-25; b<=25; b+=25)
        for(float dist:{200.f, 1500.f, 9000.f}) {
          const float ra = a*float(M_PI)/180.f, rb = b*float(M_PI)/180.f;
          Vec4 pv = Vec4(std::sin(ra)*std::cos(rb)*dist, std::sin(rb)*dist, std::cos(ra)*std::cos(rb)*dist, 1);
          if(apply(cur.proj, pv).w<=0)
            pv = Vec4(-pv.x, -pv.y, -pv.z, 1);
          const Vec4 lwc  = apply(inv, pv);             // relative to the current camera
          const Vec3 rel  = Vec3(lwc.x, lwc.y, lwc.z);
          const Vec4 clip = apply(curVp, Vec4(rel.x, rel.y, rel.z, 1));
          if(std::abs(clip.x/clip.w)>1 || std::abs(clip.y/clip.w)>1)
            continue;
          for(const Vec3& d:ds) {
            const Vec2 r = Taa::motionResidual(mc.reprojectClip, mc.viewProjectPrev, clip, d);
            // directly: the previous camera sees p and p+d; relative to it they are rel+move and rel+move+d
            const Vec4 p0 = ndcOf(prev, j, rel+move);
            const Vec4 p1 = ndcOf(prev, j, rel+move+d);
            const float ex = (p1.x-p0.x)*0.5f, ey = (p1.y-p0.y)*0.5f;
            const float err = std::hypot((r.x-ex)*float(Width), (r.y-ey)*float(Height));
            if(d.x==0 && d.y==0 && d.z==0) {
              require(r.x==0 && r.y==0, "d=0 gives a residual under a moving camera");
              zeroWorst = std::max(zeroWorst, std::hypot(r.x, r.y));
              }
            worst = std::max(worst, err);
            // no jitter in the residual: the same point and move without it
            if(jittered) {
              const auto m0 = Taa::motionCamera(cur, prev, true, Matrix4x4::mkIdentity());
              auto vp0 = cur.proj;
              vp0.mul(cur.viewLwc);
              const Vec2 r0 = Taa::motionResidual(m0.reprojectClip, m0.viewProjectPrev,
                                                  apply(vp0, Vec4(rel.x, rel.y, rel.z, 1)), d);
              worstJitter = std::max(worstJitter, std::hypot((r.x-r0.x)*float(Width), (r.y-r0.y)*float(Height)));
              }
            ++tested;
            }
          }
    }
  require(tested>100, "too few motion points in view: " + std::to_string(tested));
  require(worst<0.01f, "residual is off the direct projection by " + std::to_string(worst) + " px");
  require(worstJitter<0.01f, "jitter leaks into the residual by " + std::to_string(worstJitter) + " px");

  // a cut: no reprojection, the previous camera is this one; a still point gives 0, a moving one its move as this
  // camera sees it
  const auto j   = Taa::jitterMatrix(Taa::jitterPx(2), Width, Height);
  const auto cut = Taa::motionCamera(cur, prev, false, j);
  const auto id  = Matrix4x4::mkIdentity();
  for(int c=0; c<4; ++c)
    for(int r=0; r<4; ++r)
      require(cut.reprojectClip.at(c,r)==id.at(c,r), "a cut reprojects the camera");
  const auto same = Taa::viewProjectPrev(cur, j);
  for(int c=0; c<4; ++c)
    for(int r=0; r<4; ++r)
      require(cut.viewProjectPrev.at(c,r)==same.at(c,r), "a cut takes another previous camera than this one");
  auto curVp = j;
  curVp.mul(cur.proj);
  curVp.mul(cur.viewLwc);
  const Vec3 rel  = Vec3(apply(inv, Vec4(0, 0, 900, 1)).x, apply(inv, Vec4(0, 0, 900, 1)).y, apply(inv, Vec4(0, 0, 900, 1)).z);
  Vec3 relFront   = rel;
  if(apply(curVp, Vec4(rel.x, rel.y, rel.z, 1)).w<=0)
    relFront = Vec3(-rel.x, -rel.y, -rel.z);
  const Vec4 clip = apply(curVp, Vec4(relFront.x, relFront.y, relFront.z, 1));
  const Vec2 still = Taa::motionResidual(cut.reprojectClip, cut.viewProjectPrev, clip, Vec3());
  require(still.x==0 && still.y==0, "a still point moves on a cut");
  const Vec3 d   = Vec3(5,2,-3);
  const Vec2 mv  = Taa::motionResidual(cut.reprojectClip, cut.viewProjectPrev, clip, d);
  const Vec4 q0  = ndcOf(cur, j, relFront);
  const Vec4 q1  = ndcOf(cur, j, relFront+d);
  const float ce = std::hypot((mv.x-(q1.x-q0.x)*0.5f)*float(Width), (mv.y-(q1.y-q0.y)*0.5f)*float(Height));
  require(ce<0.01f, "a moving point on a cut is off its own move by " + std::to_string(ce) + " px");
  std::printf("motion residual: %d cases, worst %.5f px, jitter %.5f px, d=0 %.1g, cut %.5f px\n",
              tested, double(worst), double(worstJitter), double(zeroWorst), double(ce));
  }

void cameraJump() {
  const Vec3 o = Vec3(120000,4000,-95000);
  const auto a = mkView(o, Vec3(10,40,0));
  require(!Taa::isCameraJump(a, a), "a camera standing still is a jump");
  require(!Taa::isCameraJump(mkView(o+Vec3(300,0,-390),Vec3(10,40,0)), a), "4.9 m is a jump");     // 492 cm
  require( Taa::isCameraJump(mkView(o+Vec3(300,0,-410),Vec3(10,40,0)), a), "5.1 m is not a jump"); // 508 cm
  require(!Taa::isCameraJump(mkView(o,Vec3(10,69,0)), a), "29 degrees is a jump");
  require( Taa::isCameraJump(mkView(o,Vec3(10,71,0)), a), "31 degrees is not a jump");
  require( Taa::isCameraJump(mkView(o,Vec3(10,220,0)), a), "a turn about is not a jump");
  require(!Taa::isCameraJump(mkView(o,Vec3(-15,40,0)), a), "25 degrees of pitch is a jump");
  require( Taa::isCameraJump(mkView(o,Vec3(45,40,0)), a), "35 degrees of pitch is not a jump");
  const float r = Taa::rotationAngle(mkViewLwc(Vec3(10,40,0)), mkViewLwc(Vec3(10,52,0)));
  require(std::abs(r-12.f)<0.05f, "rotation angle of 12 degrees reads " + std::to_string(r));
  }
}

// the temporal upscale (graphics plan 1г): Apple's phase count and mip bias, and the longer sequence stays in a pixel
void upscaleSequence() {
  require(Taa::upscalePhases(1728, 959, 3456, 1918)==32, "2x upscale is not 32 phases");
  require(Taa::upscalePhases(2315, 1285, 3456, 1918)==18, "1.5x upscale is not 18 phases");
  require(Taa::upscalePhases(2592, 1438, 3456, 1918)==15, "1.33x upscale is not 15 phases");
  require(Taa::upscalePhases(3456, 1918, 3456, 1918)==Taa::Phases, "no upscale is not TAA's phases");
  require(std::abs(Taa::upscaleMipBias(1728, 3456) + 2.f)<1e-6f, "2x mip bias is not -2");
  require(std::abs(Taa::upscaleMipBias(3456, 3456) + 1.f)<1e-6f, "1x mip bias is not -1");
  require(Taa::upscalePhases(2227, 1253, 3840, 2160)==24, "balanced 4K phase count");
  require(Taa::upscalePhases(1280, 720, 3840, 2160)==72, "ultra performance 4K phase count");
  for(uint32_t phases : {18u, 24u, 32u, 72u}) {
    float sx = 0, sy = 0;
    for(uint32_t i=0; i<phases; ++i) {
      const Vec2 j = Taa::jitterPx(i, phases);
      require(std::abs(j.x)<=0.5f && std::abs(j.y)<=0.5f, "upscale jitter beyond half a pixel");
      for(uint32_t k=0; k<i; ++k) {
        const Vec2 o = Taa::jitterPx(k, phases);
        require(o.x!=j.x || o.y!=j.y, "upscale jitter phase repeats");
        }
      const Vec2 again = Taa::jitterPx(i+phases, phases);
      require(again.x==j.x && again.y==j.y, "upscale jitter does not repeat after its phases");
      sx += j.x;
      sy += j.y;
      }
    // Halton from index 1 is not centred: -0.036/-0.033 px at 18 phases, -0.015/-0.019 at 32; the scaler knows each one
    require(std::abs(sx/float(phases))<0.06f && std::abs(sy/float(phases))<0.06f, "upscale jitter mean is not about zero");
    }
  // TAA's sequence is the first 8 of them
  for(uint32_t i=0; i<Taa::Phases; ++i) {
    const Vec2 a = Taa::jitterPx(i), b = Taa::jitterPx(i, 32);
    require(a.x==b.x && a.y==b.y, "TAA jitter changed");
    }
  }

// our own temporal upscale (graphics plan 1г, taau_resolve.frag): which input sample an output pixel takes
void upscaleTaps() {
  const float kernel = 2.29f;
  // no upscale, no jitter: the pixel itself, at its centre, with the whole share
  for(uint32_t x : {0u, 7u, 1727u}) {
    const auto t = Taa::upscaleTap(x, 3, 1728, 959, 1728, 959, Vec2(0,0));
    require(t.x==int32_t(x) && t.y==3, "1x tap is not the pixel itself");
    require(std::abs(t.offset.x)<1e-4f && std::abs(t.offset.y)<1e-4f, "1x tap is off the centre");
    require(std::abs(Taa::upscaleConfidence(t.offset, 1, 1, kernel) - 1.f)<1e-4f, "1x tap is not trusted");
    }
  // The frame moved by +jitter: texel i sampled the scene at i + 0.5 - jitter. The output pixel whose centre is
  // that very point takes it with a zero offset; a jitter the other way would miss by twice the jitter
  {
    const Vec2 j(0.25f, -0.25f);
    // 2x: output pixel 2*i has its centre at i + 0.25 of the input, i.e. texel i sampled with jitter.x = 0.25
    const auto t = Taa::upscaleTap(200, 101, 3456, 1918, 1728, 959, j);
    require(t.x==100 && t.y==50, "2x tap is not the texel under the pixel");
    require(std::abs(t.offset.x)<1e-4f && std::abs(t.offset.y)<1e-4f, "2x tap by the jitter is off the centre");
    const auto o = Taa::upscaleTap(200, 101, 3456, 1918, 1728, 959, Vec2(-j.x, -j.y));
    require(std::abs(std::abs(o.offset.x) - 0.5f)<1e-4f, "the jitter's sign does not matter");
    }
  // over the sequence every output pixel of an input texel's block gets a sample near its own centre, and each
  // frame's offset stays within half an input pixel
  for(const auto& in : {std::pair<uint32_t,uint32_t>{1728, 959}, std::pair<uint32_t,uint32_t>{2304, 1278}}) {
    const uint32_t outW = 3456, outH = 1918;
    const float    sx   = float(outW)/float(in.first), sy = float(outH)/float(in.second);
    const uint32_t n    = Taa::upscalePhases(in.first, in.second, outW, outH);
    for(uint32_t oy=600; oy<604; ++oy)
      for(uint32_t ox=900; ox<904; ++ox) {
        float best = 0, sum = 0;
        for(uint32_t i=0; i<n; ++i) {
          const auto t = Taa::upscaleTap(ox, oy, outW, outH, in.first, in.second, Taa::jitterPx(i, n));
          require(std::abs(t.offset.x)<=0.5f+1e-4f && std::abs(t.offset.y)<=0.5f+1e-4f, "tap beyond half a texel");
          const float c = Taa::upscaleConfidence(t.offset, sx, sy, kernel);
          best = std::max(best, c);
          sum += c;
          }
        require(best>0.8f, "an output pixel gets no sample near its centre: " + std::to_string(best));
        require(sum/float(n)>0.15f, "an output pixel is starved over the sequence: " + std::to_string(sum/float(n)));
        }
    }
  // the frame's edge: the tap stays inside the input
  const auto e = Taa::upscaleTap(3455, 1917, 3456, 1918, 1728, 959, Vec2(0.49f, 0.49f));
  require(e.x==1727 && e.y==958, "the tap leaves the input at the edge");
  }

// its accumulation: a fresh history takes the first near sample almost whole, a full one a small share
void upscaleShares() {
  const float wMax = 4.f, trust = 4.f;
  // after a cut: the smooth frame with the starting weight, then a sample at the centre
  const auto first = Taa::upscaleShare(1.f, Taa::UpscaleWeightInit, wMax, 0.f, trust, 0.f);
  require(first.share>0.95f, "a fresh history keeps " + std::to_string(1.f-first.share));
  // a far sample barely touches even a fresh history
  const auto far = Taa::upscaleShare(0.002f, Taa::UpscaleWeightInit, wMax, 0.f, trust, 0.f);
  require(far.share<0.05f, "a far sample takes " + std::to_string(far.share));
  // the weight fills up to the cap and stays; a full history gives a centre sample 1/(1 + wMax)
  float w = Taa::UpscaleWeightInit;
  for(int i=0; i<64; ++i)
    w = Taa::upscaleShare(0.5f, w, wMax, 0.f, trust, 0.f).weight;
  require(std::abs(w - wMax)<1e-4f, "the weight does not fill to its cap");
  const auto full = Taa::upscaleShare(1.f, w, wMax, 0.f, trust, 0.f);
  require(std::abs(full.share - 1.f/(1.f + wMax))<1e-3f, "a full history's share is " + std::to_string(full.share));
  // a history the box has moved by its own extent is trusted 1/(1 + trust) as much
  const auto clipped = Taa::upscaleShare(1.f, w, wMax, 1.f, trust, 0.f);
  require(clipped.share>0.5f, "a clipped history keeps " + std::to_string(1.f-clipped.share));
  // under the mask the frame is taken whole and the weight is emptied: the next frame is taken at once too
  const auto masked = Taa::upscaleShare(0.01f, w, wMax, 0.f, trust, 0.9f);
  require(masked.share>0.9f, "the mask leaves " + std::to_string(1.f-masked.share) + " of the history");
  const auto after = Taa::upscaleShare(1.f, masked.weight, wMax, 0.f, trust, 0.f);
  require(after.share>0.7f, "the frame after the mask keeps " + std::to_string(1.f-after.share));
  // thin smoke (a mask of 1/8 and more): a near and a far sample take the same share, so the output pixels of one
  // input texel do not differ in what changes every frame
  for(float m : {0.125f, 0.3f, 0.9f}) {
    const auto nearS = Taa::upscaleShare(1.f,     w, wMax, 0.f, trust, m);
    const auto farS  = Taa::upscaleShare(0.0001f, Taa::UpscaleWeightInit, wMax, 0.f, trust, m);
    require(std::abs(nearS.share - farS.share)<1e-5f, "the share under the mask depends on the sample's distance");
    require(nearS.share>=m && nearS.share>=1.f/(1.f + wMax), "the share under the mask " + std::to_string(m) + " is " + std::to_string(nearS.share));
    require(nearS.weight==Taa::UpscaleWeightInit, "the mask keeps the gathered weight");
    }
  // and the mask 0 changes nothing
  const auto plain = Taa::upscaleShare(0.3f, 2.f, wMax, 0.f, trust, 0.f);
  require(std::abs(plain.share - 0.3f/(2.3f + 1e-4f))<1e-6f && std::abs(plain.weight - 2.3f)<1e-6f, "mask 0 changes the share");
  // in full motion the enlarged frame has one weight at every pixel: a near and a far sample take the same share, and
  // against a full history it is the share that was asked for; a history the box has moved gives way to it at once
  const float moveConf = Taa::upscaleMoveConf(0.2f, wMax);
  const float nearM = Taa::upscaleConfInMotion(1.f,     moveConf, 1.f);
  const float farM  = Taa::upscaleConfInMotion(0.0001f, moveConf, 1.f);
  require(nearM==farM, "the weight in motion depends on the sample's distance");
  const auto moving = Taa::upscaleShare(farM, w, wMax, 0.f, trust, 0.f);
  require(std::abs(moving.share - 0.2f)<1e-3f, "the share in motion is " + std::to_string(moving.share));
  require(std::abs(moving.weight - wMax)<1e-4f, "the history loses its weight in motion");
  const auto movingClipped = Taa::upscaleShare(farM, w, wMax, 2.f, trust, 0.f);
  require(movingClipped.share>0.65f, "a clipped history in motion keeps " + std::to_string(1.f-movingClipped.share));
  // at rest nothing changes, half way the weights are mixed, and no share means no weight
  require(Taa::upscaleConfInMotion(0.3f, moveConf, 0.f)==0.3f, "the motion weight at rest");
  require(std::abs(Taa::upscaleConfInMotion(0.f, moveConf, 0.5f) - 0.5f*moveConf)<1e-6f, "the motion weight half way");
  require(Taa::upscaleMoveConf(0.f, wMax)==0.f, "no share gives a weight in motion");
  // a history in motion keeps a smaller weight, and the frame's weight for the same share is smaller with it: the
  // share in motion stays, and after a stop a sample at the centre takes half instead of a fifth
  const float capConf = Taa::upscaleMoveConf(0.2f, 1.f);
  const auto  capped  = Taa::upscaleShare(capConf, 1.f, 1.f, 0.f, trust, 0.f);
  require(std::abs(capped.share - 0.2f)<1e-3f && std::abs(capped.weight - 1.f)<1e-4f, "the share against a capped history");
  const auto  stopped = Taa::upscaleShare(1.f, capped.weight, wMax, 0.f, trust, 0.f);
  require(std::abs(stopped.share - 0.5f)<1e-3f, "the first sample after a stop takes " + std::to_string(stopped.share));
  // the history's cubic in motion: the asked one from 2 times, Catmull-Rom up to 1.5 times
  require(Taa::upscaleHistSharp(0.75f, 1728, 3456)==0.75f && Taa::upscaleHistSharp(0.75f, 1152, 3456)==0.75f, "the cubic at 2x and more");
  require(Taa::upscaleHistSharp(0.75f, 2304, 3456)==0.5f && Taa::upscaleHistSharp(0.75f, 3456, 3456)==0.5f, "the cubic up to 1.5x");
  const float hs = Taa::upscaleHistSharp(0.75f, 1975, 3456);
  require(hs>0.55f && hs<0.7f, "the cubic at 1.75x is " + std::to_string(hs));
  // the share of the frame by vidResIndex: the middle step is 2/3 under our own upscale, 3/4 under the spatial one
  require(Taa::internalScale(0.f, true)==1.f && Taa::internalScale(0.f, false)==1.f, "vidResIndex 0 is the whole frame");
  require(std::abs(Taa::internalScale(1.f, true) - 2.f/3.f)<1e-6f && Taa::internalScale(1.f, false)==0.75f, "vidResIndex 1");
  require(Taa::internalScale(2.f, true)==0.5f && Taa::internalScale(2.f, false)==0.5f, "vidResIndex 2 is a half");
  }

// the depth test of our own upscale: 1/w from the depth by the projection's offset, and what counts as hidden
void upscaleDepth() {
  const float n = 10.f, f = 100000.f;
  Matrix4x4 proj;
  proj.perspective(67.5f, 16.f/9.f, n, f);
  const float off = Taa::upscaleDepthOffset(proj);
  require(std::abs(off - n/(f - n))<1e-7f, "the depth offset is " + std::to_string(off));
  // (1 - depth) + off of two view depths are in the ratio of the depths, turned over
  auto invW = [&](float w) {
    float x = 0, y = 0, z = w, ww = 1;
    proj.project(x, y, z, ww);
    return (1.f - z/ww) + off;
    };
  for(float w : {50.f, 400.f, 5000.f, 60000.f}) {
    const float r = invW(w)/invW(2.f*w);
    require(std::abs(r - 2.f)<2e-2f, "1/w at " + std::to_string(w) + " against twice that: " + std::to_string(r));
    }
  require(Taa::upscaleDepthOffset(Matrix4x4::mkIdentity())==0.f, "no perspective has a depth offset");
  // the same surface, a slope within the tolerance and something farther are not hidden; a boot 10 % nearer is
  const float tol = 0.02f, e = invW(400.f);
  require(Taa::upscaleHidden(e, e, tol)==0.f, "a surface hides itself");
  require(Taa::upscaleHidden(e, invW(400.f/1.015f), tol)==0.f, "a slope inside the tolerance hides");
  require(Taa::upscaleHidden(e, invW(800.f), tol)==0.f, "what was farther hides");
  require(Taa::upscaleHidden(e, invW(360.f), tol)==1.f, "a surface 10 % nearer does not hide");
  const float half = Taa::upscaleHidden(e, e*1.03f, tol);
  require(half>0.4f && half<0.6f, "between one and two tolerances: " + std::to_string(half));

  // Foliage/sky silhouette slope cap: a 15 m tree next to sky must not blind disocclusion of a 3 m bandit.
  const float treeIw   = invW(1500.f);
  const float skyIw    = invW(100000.f);
  const float banditIw = invW(300.f);
  const float slopeCap = Taa::upscaleDepthSlope(treeIw, skyIw);
  require(slopeCap <= 0.25f + 1e-6f, "sky gap slope capped at 0.25, got " + std::to_string(slopeCap));
  require(Taa::upscaleHidden(treeIw, banditIw, 0.01f + slopeCap) == 1.f,
          "3 m character disoccluding 15 m foliage against sky triggers full hidden=1");

  // Off-centre 2x TAAU pixel (conf ~ 1e-5) uncovered by a moving occluder (move=0, hidden=1) must lift
  // sample confidence to 1.0 so the newly uncovered background replaces the occluder in 1 frame.
  const float offCentreConf = Taa::upscaleConfidence({0.5f, 0.5f}, 2.f, 2.f, 6.f);
  require(offCentreConf < 1e-4f, "2x TAAU corner pixel has tiny still confidence");
  const float disoccConf = Taa::upscaleConfInMotion(offCentreConf, 0.25f, 0.f, 1.f);
  require(std::abs(disoccConf - 1.f) < 1e-6f, "hidden=1 lifts confidence to 1.0");
  const float newShare = disoccConf / (disoccConf + 0.f + 1e-4f);
  require(newShare > 0.999f, "disoccluded static background replaces occluder >99.9% in 1 frame");
  }

// the resolve's blend with the reactive mask (graphics plan 1v): the mask 0 changes nothing, a spark under it keeps
// its light
void reactiveWeights() {
  const float alpha = 0.1f;
  for(float lc : {0.f, 0.2f, 1.f, 5.f, 40.f})
    for(float lh : {0.f, 0.2f, 1.f, 5.f}) {
      const auto w = Taa::resolveWeights(alpha, lc, lh, 0.f, 0.f);
      require(w.cur==alpha/(1.f+lc) && w.hist==(1.f-alpha)/(1.f+lh),
              "mask 0 changes the weights at " + std::to_string(lc) + "/" + std::to_string(lh));
      }
  // a spark of luminance 5 over a background of 0.2, this frame's mask at the ceiling 0.9; without the mask it keeps 2 %
  const float bg = 0.2f, spark = 5.f, ceiling = 0.9f;
  const auto  w0   = Taa::resolveWeights(alpha, spark, bg, 0.f, 0.f);
  const float off  = (Taa::resolveBlend(w0, spark, bg) - bg)/(spark - bg);
  require(off<0.05f, "a spark without the mask keeps " + std::to_string(off));
  const auto  w1   = Taa::resolveWeights(alpha, spark, bg, std::min(1.f, ceiling), 0.f);
  const float kept = (Taa::resolveBlend(w1, spark, bg) - bg)/(spark - bg);
  require(kept>=0.85f, "a spark under the mask 0.9 keeps " + std::to_string(kept) + " of its light");
  // the last frame's mask alone gives the same: the pixel the flame has left does not trust its history
  const auto  w2   = Taa::resolveWeights(alpha, bg, spark, 0.f, ceiling);
  const auto  w3   = Taa::resolveWeights(alpha, bg, spark, ceiling, 0.f);
  require(w2.cur==w3.cur && w2.hist==w3.hist, "the last frame's mask weighs unlike this frame's");
  require(Taa::resolveBlend(w2, bg, spark) < bg + 0.15f*(spark-bg), "the trail of a spark stays in the history");
  }

// Contrast-aware phase-scaled anti-flicker weight cap and clip-trust scaling (temporal_common.glsl)
void antiFlickerCap() {
  // Phase scaling: 32 phases (2x) boosts wBase=4 by +12 -> cap 16; 18 phases (1.5x) boosts by +5 -> cap 9;
  // native 8 phases boosts wBase=9 by +4.5 -> cap 13.5; strength=0 disables boost.
  require(std::abs(Taa::upscaleAntiFlickerBoost(4.f, 32, 1.f) - 12.f)<1e-4f, "32-phase anti-flicker boost is not 12");
  require(std::abs(Taa::upscaleAntiFlickerBoost(4.f, 18, 1.f) -  5.f)<1e-4f, "18-phase anti-flicker boost is not 5");
  require(std::abs(Taa::upscaleAntiFlickerBoost(9.f,  8, 1.f) - 4.5f)<1e-4f, "native anti-flicker boost is not 4.5");
  require(Taa::upscaleAntiFlickerBoost(4.f, 32, 0.f)==0.f, "strength 0 leaves anti-flicker boost non-zero");

  const float wBase = 4.f, wBoost = 12.f, moveW = 1.f;
  // Smooth surfaces stay strictly at wBase (fast lighting response); high-contrast edges lock at wBase + wBoost.
  require(std::abs(Taa::temporalWeightCap(wBase, wBoost, 0.02f, Taa::AntiFlickerLo, Taa::AntiFlickerHi, 0.f, moveW) - 4.f)<1e-5f,
          "smooth area exceeds wBase");
  require(std::abs(Taa::temporalWeightCap(wBase, wBoost, 0.50f, Taa::AntiFlickerLo, Taa::AntiFlickerHi, 0.f, moveW) - 16.f)<1e-5f,
          "high-contrast edge does not reach wBase + wBoost");
  const float mid = Taa::temporalWeightCap(wBase, wBoost, 0.135f, Taa::AntiFlickerLo, Taa::AntiFlickerHi, 0.f, moveW);
  require(mid>9.f && mid<11.f, "mid-contrast cap is out of smoothstep range: " + std::to_string(mid));
  // Full motion drops straight back to moveWeight regardless of contrast.
  require(std::abs(Taa::temporalWeightCap(wBase, wBoost, 0.80f, Taa::AntiFlickerLo, Taa::AntiFlickerHi, 1.f, moveW) - moveW)<1e-5f,
          "full motion does not drop cap to moveWeight");

  // Clip trust scales with wCap/wBase so a locked edge (w=16) still drops below 1 on a genuine box clip (moved=1).
  const float trustEff = Taa::temporalClipTrust(4.f, wBase, 16.f);
  require(std::abs(trustEff - 16.f)<1e-5f, "scaled clip trust is not 16");
  const auto clipped = Taa::upscaleShare(1.f, 16.f, 16.f, 1.f, trustEff, 0.f);
  require(clipped.share>0.5f, "locked edge fails to yield on a genuine box clip: " + std::to_string(clipped.share));
  require(Taa::temporalClipTrust(4.f, wBase, 1.f)==4.f, "clip trust shrinks below base when moving");

  // Temporal box envelope decay & soft static clip/decay helpers: strength=0 restores exact hard clip;
  // strength=1 engages the clean-static anti-strobe defaults.
  require(Taa::temporalBoxDecay(0.f)==0.f && std::abs(Taa::temporalBoxDecay(1.f) - Taa::AntiFlickerBoxDecay)<1e-6f,
          "temporalBoxDecay endpoints");
  require(Taa::temporalStaticClip(0.f)==1.f && std::abs(Taa::temporalStaticClip(1.f) - Taa::AntiFlickerStaticClip)<1e-6f,
          "temporalStaticClip endpoints");
  require(Taa::temporalStaticDecay(0.f)==0.f && std::abs(Taa::temporalStaticDecay(1.f) - Taa::AntiFlickerStaticDecay)<1e-6f,
          "temporalStaticDecay endpoints");
  require(Taa::temporalBoxDecay(2.f)==Taa::AntiFlickerBoxDecay &&
          Taa::temporalStaticClip(2.f)==Taa::AntiFlickerStaticClip &&
          Taa::temporalStaticDecay(2.f)==Taa::AntiFlickerStaticDecay,
          "anti-flicker static helpers must clamp strength at 1");
  }

// What the anti-flicker may hold where nothing moves (historyApart, temporal_common.glsl): a needle that this frame's
// samples have missed, but neither the figure that has left the point nor the light before a shadow came over it
void antiFlickerApart() {
  // the variance box of a 3x3 with `n` texels of `b` among those of `a`, inside its min-max
  struct Box { Vec3 mid, ext; };
  auto box = [](float a, float b, int n) {
    const float mean = (a*float(9-n) + b*float(n))/9.f, sigma = std::abs(a-b)*std::sqrt(float(n*(9-n)))/9.f;
    const float lo = std::max(mean-sigma, std::min(a,b)), hi = std::min(mean+sigma, std::max(a,b));
    return Box{Vec3((hi+lo)*0.5f,0,0), Vec3((hi-lo)*0.5f,0,0)};
    };
  auto apart = [](const Box& b, float p) { return Taa::historyApart(Taa::boxDistance(b.mid, b.ext, Vec3(p,0,0))); };

  const float sky = 1.f, needle = 0.2f;
  // the needle is missed: all nine texels are sky; the history beside the needle's pixel is sky within a few per cent
  const Box missed = box(sky, sky, 0);
  require(apart(missed, needle)==1.f, "a needle's own colour is taken for the sky's");
  require(apart(missed, 0.95f)==0.f,  "the sky beside a missed needle no longer holds it");

  // cobbles, a third of them dark joints, before and after a shadow has come over them
  const Box lit = box(1.f, 0.5f, 3), shaded = box(0.25f, 0.125f, 3);
  require(apart(shaded, 1.f)==1.f && apart(shaded, 0.5f)==1.f, "the light stays under a shadow");
  require(apart(lit, 0.25f)==1.f, "the shadow stays where it has left");
  }

// Normal-variance specular AA (specularaa.h / specular_aa.glsl)
void specularAaMath() {
  // Zero variance preserves roughness exactly (flat surfaces and flat normal maps unchanged).
  for(float r : {0.08f, 0.25f, 0.5f, 0.85f, 1.0f})
    require(std::abs(SpecularAa::roughness(r, 0.f) - r)<1e-5f, "zero normal variance changes roughness");
  // Glossy surface with rapid normal variation roughens significantly; threshold caps the maximum floor.
  const float glossy = SpecularAa::roughness(0.15f, 1.0f);
  require(glossy>0.6f && glossy<0.7f, "glossy specular AA roughness out of range: " + std::to_string(glossy));
  const float capped = SpecularAa::roughness(0.05f, 100.f);
  require(std::abs(capped - std::sqrt(std::sqrt(SpecularAa::DefaultThreshold)))<1e-3f,
          "specular AA threshold cap broken: " + std::to_string(capped));
  // Already rough matte surface barely shifts.
  const float matte = SpecularAa::roughness(0.85f, 0.4f);
  require(matte>=0.85f && matte<0.90f, "matte roughness shifted too much: " + std::to_string(matte));
  }

// Display tonemappers (tonemapping.h / tonemapping.glsl): AgX Punchy/Base, PBR Neutral, ACES
void tonemapMath() {
  // Parsing mode names and AgX look overrides.
  Tonemap::Mode m = Tonemap::Mode::Aces;
  require(Tonemap::parseMode("aces", m) && m==Tonemap::Mode::Aces, "parse aces");
  require(Tonemap::parseMode("agx", m) && m==Tonemap::Mode::Agx, "parse agx");
  require(Tonemap::parseMode("agx-base", m) && m==Tonemap::Mode::AgxBase, "parse agx-base");
  require(Tonemap::parseMode("neutral", m) && m==Tonemap::Mode::PbrNeutral, "parse neutral");
  require(!Tonemap::parseMode("unknown", m), "reject unknown tonemap mode");
  Tonemap::Look lk = Tonemap::AgxDefaultLook;
  require(Tonemap::parseLook("1.6,1.25,1.3", lk) &&
          std::abs(lk.exposure - 1.6f)<1e-5f && std::abs(lk.power - 1.25f)<1e-5f && std::abs(lk.saturation - 1.3f)<1e-5f,
          "parse JIVAT_AGX_LOOK");

  // Neutral grey ramp: strictly monotonic, finite, [0, 1], and zero chromatic tint across all 4 modes.
  for(auto mode : {Tonemap::Mode::Aces, Tonemap::Mode::Agx, Tonemap::Mode::AgxBase, Tonemap::Mode::PbrNeutral}) {
    Tonemap::VideoSettings s;
    const auto look = Tonemap::defaultLook(mode);
    s.tonemapMode   = uint32_t(mode);
    s.agxExposure   = look.exposure;
    s.agxPower      = look.power;
    s.agxSaturation = look.saturation;
    float prev = -1.f;
    for(float x : {0.f, 0.01f, 0.05f, 0.10f, 0.18f, 0.5f, 1.f, 2.f, 8.f, 64.f, 1000.f}) {
      const Vec3 o = Tonemap::gameTonemap({x, x, x}, s);
      require(std::isfinite(o.x) && std::isfinite(o.y) && std::isfinite(o.z), "tonemap non-finite output");
      require(o.x>=0.f && o.x<=1.f && o.y>=0.f && o.y<=1.f && o.z>=0.f && o.z<=1.f, "tonemap out of [0,1]");
      require(std::abs(o.x - o.y)<1e-4f && std::abs(o.y - o.z)<1e-4f,
              "tonemap tinted neutral grey in mode " + std::string(Tonemap::modeName(mode)));
      require(o.x>=prev - 1e-6f, "tonemap not monotonic in mode " + std::string(Tonemap::modeName(mode)));
      prev = o.x;
      }
    }

  // Hot orange flame core (8.0, 1.8, 0.15): ACES clips to flat yellow (low blue),
  // whereas AgX Punchy smoothly lifts blue toward incandescent white-gold.
  Tonemap::VideoSettings sAces, sAgx;
  sAces.tonemapMode = uint32_t(Tonemap::Mode::Aces);
  sAgx.tonemapMode  = uint32_t(Tonemap::Mode::Agx);
  const Vec3 fireAces = Tonemap::gameTonemap({8.f, 1.8f, 0.15f}, sAces);
  const Vec3 fireAgx  = Tonemap::gameTonemap({8.f, 1.8f, 0.15f}, sAgx);
  require(fireAgx.z > fireAces.z + 0.15f, "AgX flame core must desaturate toward white more than ACES");
  require(fireAgx.x >= fireAgx.y && fireAgx.y > fireAgx.z, "AgX flame core preserves warm ordering R >= G > B");

  // Midtone red banner (0.5, 0.05, 0.04): AgX Punchy preserves vivid red saturation (no pink washout).
  const Vec3 redAgx = Tonemap::gameTonemap({0.5f, 0.05f, 0.04f}, sAgx);
  require(redAgx.x > 0.75f && redAgx.y < 0.35f, "AgX Punchy washed out midtone red");
  }

// Water reflections (reflections.h / water_reflection.frag): mode parsing, capability fallback, 4-edge SSR fade
void reflectionsMath() {
  Reflections::Mode m = Reflections::Mode::Sky;
  require(Reflections::parseMode("auto", m) && m==Reflections::Mode::Auto, "parse auto");
  require(Reflections::parseMode("rt", m) && m==Reflections::Mode::Rt, "parse rt");
  require(Reflections::parseMode("rt-only", m) && m==Reflections::Mode::Rt, "parse rt-only alias");
  require(Reflections::parseMode("hybrid", m) && m==Reflections::Mode::Hybrid, "parse hybrid");
  require(Reflections::parseMode("ssr", m) && m==Reflections::Mode::Ssr, "parse ssr");
  require(Reflections::parseMode("sky", m) && m==Reflections::Mode::Sky, "parse sky");
  require(Reflections::parseMode("0", m) && m==Reflections::Mode::Sky, "parse 0");
  require(!Reflections::parseMode("bogus", m), "reject unknown reflections mode");

  // Auto resolves to Rt on ray-query GPU with env mapping, Ssr without ray-query, Sky when env mapping disabled.
  require(Reflections::resolveMode(Reflections::Mode::Auto, true,  true )==Reflections::Mode::Rt,  "auto + rq -> rt");
  require(Reflections::resolveMode(Reflections::Mode::Auto, false, true )==Reflections::Mode::Ssr, "auto - rq -> ssr");
  require(Reflections::resolveMode(Reflections::Mode::Auto, true,  false)==Reflections::Mode::Sky, "auto - env -> sky");
  // Explicit Rt/Hybrid fall back cleanly to Ssr when GPU lacks ray query.
  require(Reflections::resolveMode(Reflections::Mode::Rt,     false, false)==Reflections::Mode::Ssr, "rt - rq -> ssr");
  require(Reflections::resolveMode(Reflections::Mode::Hybrid, true,  false)==Reflections::Mode::Hybrid, "hybrid + rq");
  require(Reflections::resolveMode(Reflections::Mode::Hybrid, false, true )==Reflections::Mode::Ssr, "hybrid - rq -> ssr");
  require(Reflections::resolveMode(Reflections::Mode::Ssr,    true,  false)==Reflections::Mode::Ssr, "explicit ssr");
  require(Reflections::resolveMode(Reflections::Mode::Sky,    true,  true )==Reflections::Mode::Sky, "explicit sky");

  // 4-edge SSR fade: 0 at all four borders, 1 across interior, symmetric in x and y.
  require(Reflections::ssrEdgeFade(0.0f, 0.5f)==0.0f && Reflections::ssrEdgeFade(1.0f, 0.5f)==0.0f, "fade x borders");
  require(Reflections::ssrEdgeFade(0.5f, 0.0f)==0.0f && Reflections::ssrEdgeFade(0.5f, 1.0f)==0.0f, "fade y borders");
  require(Reflections::ssrEdgeFade(0.5f, 0.5f)==1.0f, "fade center is 1");
  require(Reflections::ssrEdgeFade(0.10f, 0.90f)==1.0f, "fade inside 8% margin is 1");
  const float fL = Reflections::ssrEdgeFade(0.04f, 0.5f);
  const float fR = Reflections::ssrEdgeFade(0.96f, 0.5f);
  const float fT = Reflections::ssrEdgeFade(0.5f, 0.04f);
  const float fB = Reflections::ssrEdgeFade(0.5f, 0.96f);
  require(fL > 0.4f && fL < 0.6f, "fade midpoint near 0.5");
  require(std::abs(fL - fR)<1e-5f && std::abs(fL - fT)<1e-5f && std::abs(fT - fB)<1e-5f, "fade symmetric on all 4 edges");

  // PBR surface reflection handoff (step 2): rough wood stays untouched (0.0), smooth glass & polished metal
  // (r <= 0.30) take 1.0 traced RT, medium gloss blends smoothly over 0.30..0.45, brushed metals >= 0.45 go
  // 100% to noise-free directional L2 GI probes.
  require(Reflections::surfaceReflWeight(0.85f, 0.0f)==0.0f, "rough wood must have 0 surface refl weight");
  require(Reflections::surfaceReflWeight(0.80f, 0.0f)==0.0f, "rough dielectric 0.80 excluded");
  require(Reflections::surfaceReflWeight(0.25f, 0.0f)==1.0f, "window glass takes full traced reflections");
  require(Reflections::surfaceReflWeight(0.15f, 0.90f)==1.0f, "polished metal takes full traced reflections");
  const float glossMid = Reflections::surfaceReflWeight(0.375f, 0.80f);
  require(glossMid > 0.45f && glossMid < 0.55f, "medium gloss blends smoothly around 0.5 at r=0.375");
  require(Reflections::surfaceReflWeight(0.55f, 0.85f)==0.0f, "brushed metal >= 0.45 goes 100% to L2 GI probes");
  // Monotonic non-increasing in roughness for metals.
  float prevW = 1.0f;
  for(int i=0; i<=100; ++i) {
    const float r = float(i) * 0.01f;
    const float w = Reflections::surfaceReflWeight(r, 1.0f);
    require(w >= 0.0f && w <= 1.0f && w <= prevW + 1e-6f, "surfaceReflWeight monotonic in [0,1]");
    prevW = w;
    }

  // Stage 3B: 5-mip conservative MIN-depth HZB dimensions & JIVAT_REFL_HZB precedence.
  {
    const auto hz1440 = Reflections::hzbSize(2560u, 1440u);
    require(hz1440.w==1280u && hz1440.h==720u, "hzbSize(2560,1440) exact 1280x720");
    const auto hz1080 = Reflections::hzbSize(1920u, 1080u);
    require(hz1080.w==960u && hz1080.h==544u, "hzbSize(1920,1080) 16-aligned 960x544");
    const auto hzOdd = Reflections::hzbSize(65u, 33u);
    require(hzOdd.w==48u && hzOdd.h==32u, "hzbSize(65,33) 16-aligned 48x32");
    const auto hzTiny = Reflections::hzbSize(1u, 1u);
    require(hzTiny.w==16u && hzTiny.h==16u, "hzbSize(1,1) floor 16x16");
    for(uint32_t dim : {1u, 17u, 32u, 33u, 65u, 720u, 1080u, 1440u, 2560u, 3840u}) {
      const auto hs = Reflections::hzbSize(dim, dim);
      require((hs.w % 16u)==0u && hs.w >= 16u && (hs.w * 2u) >= dim,
              "hzbSize always 16-aligned and covers full viewport");
      }
    Reflections::setHzbOverride(std::nullopt);
    require(Reflections::resolveHzb(true, nullptr), "hzb default ini true");
    require(!Reflections::resolveHzb(false, nullptr), "hzb ini false");
    require(!Reflections::resolveHzb(true, "0"), "hzb env=0 overrides ini");
    require(Reflections::resolveHzb(false, "1"), "hzb env=1 overrides ini");
    require(Reflections::resolveHzb(true, "bogus"), "hzb invalid env falls back to ini");
    Reflections::setHzbOverride(false);
    require(!Reflections::resolveHzb(true, "1") && !Reflections::isHzbEnabled(true), "hzb override beats env");
    Reflections::setHzbOverride(std::nullopt);
    require((Reflections::FlagUseHzb & Reflections::FlagUseSsr)==0u &&
            (Reflections::FlagUseHzb & Reflections::FlagHalfResPhaseMask)==0u,
            "FlagUseHzb bit must not overlap other reflection flags");
  }
  }

// Stage 3B: MegaLights-style stochastic soft lamp shadows (vsmlampshadow.h / light.frag)
void vsmLampShadowMath() {
  using M = VsmLampShadow::Mode;
  M m = M::Hard;
  require(VsmLampShadow::parseMode("0", m) && m==M::Hard, "parse lamp hard 0");
  require(VsmLampShadow::parseMode("hard", m) && m==M::Hard, "parse lamp hard");
  require(VsmLampShadow::parseMode("1", m) && m==M::Pcss, "parse lamp pcss 1");
  require(VsmLampShadow::parseMode("pcss", m) && m==M::Pcss, "parse lamp pcss");
  require(VsmLampShadow::parseMode("2", m) && m==M::Stochastic, "parse lamp stochastic 2");
  require(VsmLampShadow::parseMode("stochastic", m) && m==M::Stochastic, "parse lamp stochastic");
  require(VsmLampShadow::parseMode("megalights", m) && m==M::Stochastic, "parse lamp megalights alias");
  require(!VsmLampShadow::parseMode("invalid", m), "reject invalid lamp mode");

  // Precedence: JIVAT_VSM_LAMP_STOCHASTIC > JIVAT_VSM_LAMP_SOFT > ini
  require(VsmLampShadow::resolveMode(M::Pcss, nullptr, nullptr, false)==M::Pcss, "desktop default pcss");
  require(VsmLampShadow::resolveMode(M::Stochastic, nullptr, nullptr, true)==M::Stochastic, "apple default stochastic");
  require(VsmLampShadow::resolveMode(M::Stochastic, "0", nullptr, true)==M::Hard, "env soft=0 forces hard");
  require(VsmLampShadow::resolveMode(M::Pcss, "2", nullptr, false)==M::Stochastic, "env soft=2 forces stochastic");
  require(VsmLampShadow::resolveMode(M::Pcss, "1", "1", false)==M::Stochastic, "env stochastic=1 beats soft=1");
  require(VsmLampShadow::resolveMode(M::Stochastic, nullptr, "0", true)==M::Hard, "apple kill switch stochastic=0 -> hard");
  require(VsmLampShadow::resolveMode(M::Stochastic, nullptr, "0", false)==M::Pcss, "desktop kill switch stochastic=0 -> pcss");
  require(VsmLampShadow::resolveMode(M::Hard, nullptr, "0", false)==M::Hard, "stochastic=0 keeps explicit hard");

  // Stratified outer-annulus blocker probe spans [0.5, 1.0] monotonically across xi in [0, 1].
  require(std::abs(VsmLampShadow::outerProbeRadius(0.0f) - 0.5f) < 1e-6f, "outer probe min radius 0.5");
  require(std::abs(VsmLampShadow::outerProbeRadius(1.0f) - 1.0f) < 1e-6f, "outer probe max radius 1.0");
  float prevR = 0.0f;
  for(int i=0; i<=32; ++i) {
    const float r = VsmLampShadow::outerProbeRadius(float(i) / 32.0f);
    require(r >= 0.5f - 1e-6f && r <= 1.0f + 1e-6f && r >= prevR - 1e-6f, "outer probe monotonic in [0.5, 1.0]");
    prevR = r;
    }
  }

// Dynamic color grading (grading.h / tonemapping.glsl)
void gradingMath() {
  Grading::Mode m = Grading::Mode::Natural;
  require(Grading::parseMode("off", m) && m==Grading::Mode::Off, "parse grading off");
  require(Grading::parseMode("natural", m) && m==Grading::Mode::Natural, "parse grading natural");
  require(Grading::parseMode("gothic", m) && m==Grading::Mode::Gothic, "parse grading gothic");
  require(Grading::parseMode("vivid", m) && m==Grading::Mode::Vivid, "parse grading vivid");
  require(!Grading::parseMode("unknown", m), "reject unknown grading mode");

  // Mode::Off and underwater produce exact identity (zero tint, zero vibrance, zero vignette).
  const auto offP = Grading::evaluate(Grading::Mode::Off, 0.5f, 1.f, false, 1.f);
  require(offP.balance.x==1.f && offP.balance.y==1.f && offP.balance.z==1.f && offP.balance.w==0.f, "off balance identity");
  require(offP.shadows.x==1.f && offP.shadows.y==1.f && offP.shadows.z==1.f, "off shadows identity");
  require(offP.highlights.x==1.f && offP.highlights.y==1.f && offP.highlights.z==1.f && offP.highlights.w==0.f, "off highlights identity");
  const auto uwP = Grading::evaluate(Grading::Mode::Gothic, 0.1f, 0.2f, true, 1.f);
  require(uwP.balance.w==0.f && uwP.highlights.w==0.f && uwP.balance.x==1.f, "underwater grading neutral");

  // Natural profile: golden hour is warmer than night, indoor is warmer than outdoor night, dialogue increases vignette.
  const auto dayN    = Grading::evaluate(Grading::Mode::Natural,  0.65f, 1.f, false, 0.f);
  const auto goldenN = Grading::evaluate(Grading::Mode::Natural,  0.08f, 1.f, false, 0.f);
  const auto nightN  = Grading::evaluate(Grading::Mode::Natural, -0.35f, 1.f, false, 0.f);
  const auto indoorN = Grading::evaluate(Grading::Mode::Natural, -0.35f, 0.f, false, 0.f);
  const auto dlgN    = Grading::evaluate(Grading::Mode::Natural,  0.65f, 1.f, false, 1.f);
  require(goldenN.balance.x > nightN.balance.x && goldenN.balance.z < nightN.balance.z, "golden hour warmer than night");
  require(indoorN.balance.x > nightN.balance.x && indoorN.balance.z < nightN.balance.z, "indoor warmer than outdoor night");
  require(dlgN.highlights.w > dayN.highlights.w + 0.05f, "dialogue adds subtle vignette emphasis");

  // Vignette darkens corners smoothly and leaves screen center untouched.
  Tonemap::VideoSettings s;
  s.gradeHighlights.w = 0.20f;
  const Vec3 center = Tonemap::gameTonemap({0.5f, 0.5f, 0.5f}, s, {0.5f, 0.5f});
  const Vec3 corner = Tonemap::gameTonemap({0.5f, 0.5f, 0.5f}, s, {0.0f, 0.0f});
  Tonemap::VideoSettings s0;
  const Vec3 center0 = Tonemap::gameTonemap({0.5f, 0.5f, 0.5f}, s0, {0.5f, 0.5f});
  require(std::abs(center.x - center0.x)<1e-6f, "vignette must leave center untouched");
  require(corner.x < center.x && corner.x > center.x * 0.75f, "vignette darkens corners subtly");
  }

// Dialogue Depth of Field CoC math (dof.h / dof_common.glsl)
void dofMath() {
  Dof::Mode m = Dof::Mode::Dialog;
  require(Dof::parseMode("off", m) && m==Dof::Mode::Off, "parse dof off");
  require(Dof::parseMode("dialog", m) && m==Dof::Mode::Dialog, "parse dof dialog");
  require(Dof::parseMode("on", m) && m==Dof::Mode::On, "parse dof on");
  require(!Dof::parseMode("bogus", m), "reject unknown dof mode");

  const auto p = Dof::makeParams(180.f, 1080u, 1.f, 0.75f, 1.f);
  require(p.deadZoneCm >= 36.f && p.maxFarPx > 10.f && p.maxNearPx > 5.f, "1080p dialogue DoF defaults");

  // Dead zone around speaker head (focusDist +- deadZone) must return exact 0 CoC.
  require(Dof::evalSignedCoC(180.f, p)==0.f, "exact focus plane CoC == 0");
  require(Dof::evalSignedCoC(180.f - p.deadZoneCm * 0.9f, p)==0.f, "near edge of dead zone CoC == 0");
  require(Dof::evalSignedCoC(180.f + p.deadZoneCm * 0.9f, p)==0.f, "far edge of dead zone CoC == 0");

  // Far background CoC is positive, monotonic in depth, and bounded by maxFarPx.
  float prevFar = 0.f;
  for(float z : {230.f, 300.f, 450.f, 800.f, 2000.f, 50000.f}) {
    const float c = Dof::evalSignedCoC(z, p);
    require(c > 0.f && c <= p.maxFarPx + 1e-5f && c >= prevFar - 1e-6f, "far CoC positive & monotonic");
    prevFar = c;
    }
  require(std::abs(prevFar - p.maxFarPx)<1e-3f, "far CoC reaches maxFarPx at distant background");

  // Near foreground CoC is negative and bounded by -maxNearPx.
  const float nearShoulder = Dof::evalSignedCoC(90.f, p);
  const float nearClose    = Dof::evalSignedCoC(30.f, p);
  require(nearShoulder < 0.f && nearClose <= nearShoulder && nearClose >= -p.maxNearPx - 1e-5f,
          "near CoC negative & clamped");

  // Resolution scaling: 1440p bokeh pixel radius scales cleanly by 1440/1080 = 1.333x.
  const auto p1440 = Dof::makeParams(180.f, 1440u, 1.f, 0.75f, 1.f);
  require(std::abs(p1440.maxFarPx / p.maxFarPx - (1440.f / 1080.f)) < 1e-4f, "DoF radius scales with height");
  }

// Human skin Separable SSS (skinsss.h / sss_blur.frag): kernel energy conservation, chromatic scatter ordering,
// symmetric pass early-out, and Gothic skin texture tagging.
void skinSssMath() {
  // 1. Kernel weight sums must equal 1.000 per RGB channel (exact energy conservation on uniform lighting).
  Vec3 sum = {0.f, 0.f, 0.f};
  for(size_t i=0; i<SkinSss::Kernel.size(); ++i) {
    const float mult = (i==0) ? 1.f : 2.f;
    sum.x += mult * SkinSss::Kernel[i].weight.x;
    sum.y += mult * SkinSss::Kernel[i].weight.y;
    sum.z += mult * SkinSss::Kernel[i].weight.z;
    if(i>0)
      require(SkinSss::Kernel[i].offset > SkinSss::Kernel[i-1].offset, "SSS tap offsets strictly increasing");
    }
  require(std::abs(sum.x - 1.f) < 1e-4f && std::abs(sum.y - 1.f) < 1e-4f && std::abs(sum.z - 1.f) < 1e-4f,
          "SSS kernel must conserve energy per channel");

  // 2. Physical hemoglobin chromatic ordering: blue stays sharpest at center (B > G > R), red scatters widest at outer taps (R > G > B).
  require(SkinSss::Kernel[0].weight.z > SkinSss::Kernel[0].weight.y &&
          SkinSss::Kernel[0].weight.y > SkinSss::Kernel[0].weight.x,
          "center tap must preserve blue > green > red");
  for(size_t i=2; i<SkinSss::Kernel.size(); ++i) {
    require(SkinSss::Kernel[i].weight.x > SkinSss::Kernel[i].weight.y &&
            SkinSss::Kernel[i].weight.y > SkinSss::Kernel[i].weight.z,
            "outer taps must scatter red > green > blue");
    }

  // 3. Single-source defaults and bit-identical pxHalfPerInvZ across Pass 0 (H) and Pass 1 (V).
  require(std::abs(SkinSss::DefaultWidthCm - 1.0f) < 1e-6f &&
          std::abs(SkinSss::DefaultStrength - 0.55f) < 1e-6f,
          "default SSS widthCm=1.0 and strength=0.55 preserve 4K normal wrinkles");
  const auto pH = SkinSss::makePush(0u, 1920u, 1080u, 1.732f, SkinSss::DefaultWidthCm, SkinSss::DefaultStrength);
  const auto pV = SkinSss::makePush(1u, 1920u, 1080u, 1.732f, SkinSss::DefaultWidthCm, SkinSss::DefaultStrength);
  require(pH.pxHalfPerInvZ == pV.pxHalfPerInvZ && pH.pxHalfPerInvZ > 400.f,
          "H and V passes must share bit-identical pixel span");
  require(pH.passIndex==0u && pV.passIndex==1u && pH.minStepPx==pV.minStepPx, "pass indices and minStepPx match");
  // Distant NPC (~40 m = 4000 cm) must fall below minStepPx (< 0.35) and skip extra fetches.
  require(pH.pxHalfPerInvZ / 4000.f < pH.minStepPx, "distant NPC early-out");
  // Close-up portrait (100 cm) must have crisp ~4.7 px half-span (preserves forehead creases and pores).
  const float closePx = pH.pxHalfPerInvZ / 100.f;
  require(closePx > 4.f && closePx < 6.f, "portrait scatter span in expected range: " + std::to_string(closePx));

  // 4. Gothic skin texture auto-detection: matches heads and bare bodies, rejects armor/stone/wood/water.
  require(SkinSss::isGothicSkinTexture("HUM_HEAD_V9_C0.TGA"), "hero head skin");
  require(SkinSss::isGothicSkinTexture("hum_head_thief_v0_c1.tga"), "case-insensitive NPC head");
  require(SkinSss::isGothicSkinTexture("textures/HUM_BODY_NAKED_V9_C0.TGA"), "bare body with path");
  require(!SkinSss::isGothicSkinTexture("ARMOR_PAL_H.TGA"), "reject paladin armor");
  require(!SkinSss::isGothicSkinTexture("NW_CITY_WALL_01.TGA"), "reject city wall");
  require(!SkinSss::isGothicSkinTexture("HUM_HEAD.TGA"), "reject missing underscore");
  require(!SkinSss::isGothicSkinTexture(""), "reject empty");

  // 5. Switch parser.
  bool on = false;
  require(SkinSss::parseSwitch("on", on) && on, "parse on");
  require(SkinSss::parseSwitch("1", on) && on, "parse 1");
  require(SkinSss::parseSwitch("off", on) && !on, "parse off");
  require(SkinSss::parseSwitch("0", on) && !on, "parse 0");
  require(!SkinSss::parseSwitch("maybe", on), "reject invalid switch");
  }

// Rain wetness, puddle dynamics & push layout (wetness.h / wet_surface.frag).
void wetnessMath() {
  // 1. Accumulation in rain & post-rain drying (faster in direct sun than shade).
  Wetness::State st;
  require(st.wetness == 0.f && st.puddleLevel == 0.f && st.rippleIntensity == 0.f, "initial state is dry");
  for(int i=0; i<30; ++i)
    Wetness::step(st, 1.f, 1.f, 0.f);
  require(st.wetness > 0.99f && st.puddleLevel > 0.99f && st.rippleIntensity > 0.99f,
          "30s heavy rain reaches full soak, puddles & ripples");

  // Stop rain: ripples stop immediately while still mirror puddles linger and dry gradually.
  Wetness::State shade = st, sun = st;
  Wetness::step(shade, 1.f, 0.f, 0.f);
  Wetness::step(sun,   1.f, 0.f, 0.6f);
  require(shade.rippleIntensity == 0.f && shade.puddleLevel > 0.95f,
          "post-rain puddles remain calm mirrors without ripples");
  require(sun.wetness < shade.wetness, "direct sunlight dries faster than shade");

  for(int i=0; i<100; ++i)
    Wetness::step(shade, 1.f, 0.f, 0.f);
  require(shade.wetness == 0.f && shade.puddleLevel == 0.f, "dries back to 0 after ~90s");

  // 2. Puddles lag behind initial dampness (light drizzle dampens without flooding).
  const auto damp = Wetness::makeInstant(0.f, 0.20f);
  require(damp.wetness == 0.20f && damp.puddleLevel == 0.f, "light dampness produces zero standing puddles");
  const auto stillPuddles = Wetness::makeInstant(0.f, 1.f);
  require(stillPuddles.puddleLevel == 1.f && stillPuddles.rippleIntensity == 0.f,
          "rain=0 wet=1 creates calm mirror puddles");
  const auto storm = Wetness::makeInstant(1.f);
  require(storm.wetness == 1.f && storm.puddleLevel == 1.f && storm.rippleIntensity == 1.f,
          "instant storm reaches full wetness, puddles & ripples");

  // 3. Push constant packing & time wrap.
  const auto push = Wetness::makePush(storm, 3601250ull, true, true);
  require(std::abs(push.timeSec - 1.25f) < 1e-4f, "time wraps cleanly at 3600 s");
  require(push.flags == (Wetness::FlagHasOrm | Wetness::FlagHasRt), "push flags match");

  // 4. Switch & level parsers.
  bool on = false;
  require(Wetness::parseSwitch("on", on) && on && Wetness::parseSwitch("0", on) && !on, "wet switch parser");
  float lvl = -1.f;
  require(Wetness::parseLevel("off", lvl) && lvl == 0.f, "parse off");
  require(Wetness::parseLevel("light", lvl) && std::abs(lvl - 0.45f) < 1e-4f, "parse light");
  require(Wetness::parseLevel("heavy", lvl) && lvl == 1.f, "parse heavy");
  require(Wetness::parseLevel("0.65", lvl) && std::abs(lvl - 0.65f) < 1e-4f, "parse numeric");
  require(Wetness::parseLevel("2.5", lvl) && lvl == 1.f, "clamp > 1");
  require(!Wetness::parseLevel("bogus", lvl), "reject invalid level");

  // 5. Puddle distance fade & far grazing-angle roughness softening.
  require(Wetness::puddleDistanceFade(500.f) == 1.f, "near puddles keep full weight");
  require(Wetness::puddleDistanceFade(1800.f) == 1.f, "puddle fade starts at 18 m");
  const float midPuddleFade = Wetness::puddleDistanceFade(3000.f);
  require(midPuddleFade > 0.4f && midPuddleFade < 0.6f, "mid-range puddle fade at 30 m is smooth");
  require(Wetness::puddleDistanceFade(4200.f) == 0.f, "distant puddles >42 m fade to wet stone");
  require(std::abs(Wetness::puddleRoughness(500.f, 0.10f) - Wetness::PuddleBaseRough) < 1e-5f,
          "close puddles keep crisp 0.022 mirror roughness even at shallow angle");
  require(std::abs(Wetness::puddleRoughness(2500.f, 0.50f) - Wetness::PuddleBaseRough) < 1e-5f,
          "steep mid-range puddles stay crisp");
  const float farGrazingRough = Wetness::puddleRoughness(2500.f, 0.05f);
  require(farGrazingRough > 0.09f && farGrazingRough < 0.11f,
          "far grazing puddles lift roughness smoothly to avoid flat-sky sheets");
  }

// Height-map Parallax Occlusion Mapping (parallax.h / parallax.glsl, step D4).
void parallaxMath() {
  // 1. Distance & grazing-angle fade.
  require(Parallax::fadeWeight(200.f, 0.8f) == 1.f, "close head-on surface gets full POM");
  require(Parallax::fadeWeight(2000.f, 0.8f) == 0.f, "far surface >16m skips POM cleanly");
  require(Parallax::fadeWeight(300.f, 0.05f) == 0.f, "grazing angle <0.08 skips POM to prevent silhouette swim");
  const float midFade = Parallax::fadeWeight(1200.f, 0.8f);
  require(midFade > 0.4f && midFade < 0.6f, "mid-range distance fade is smooth");

  // 2. Adaptive step count increases at oblique angles and stays bounded in [MinSteps, MaxSteps].
  const int stepsHeadOn  = Parallax::stepCount(1.f);
  const int stepsOblique = Parallax::stepCount(0.15f);
  require(stepsHeadOn == Parallax::MinSteps, "head-on uses minimum steps");
  require(stepsOblique > stepsHeadOn && stepsOblique <= Parallax::MaxSteps,
          "oblique angle increases step count within bounds");
  require(Parallax::stepCount(0.f) == Parallax::MaxSteps, "grazing uses max steps");

  // 3. Switch & params helpers.
  Parallax::Params p;
  require(!p.enabled(), "default parallax params disabled");
  p.scale = Parallax::DefaultScale;
  require(p.enabled(), "positive scale enables parallax");
  bool on = false;
  require(Parallax::parseSwitch("on", on) && on && Parallax::parseSwitch("off", on) && !on, "pom switch parser");
  require(!Parallax::parseSwitch("invalid", on), "reject invalid pom switch");
  }

// Volumetric point lights in fog (volumetriclights.h / light_vol.frag / light_vol_apply.frag).
void volumetricLightsMath() {
  require(VolumetricLights::gridWidth(true,nullptr)==160 && VolumetricLights::gridWidth(true,"compact")==160,
          "the default grid must match explicit compact");
  require(VolumetricLights::gridWidth(false,nullptr)==0 && VolumetricLights::gridWidth(true,"0")==0,
          "missing grid prerequisites and explicit opt-out must retain the legacy fog path");
  require(VolumetricLights::gridWidth(true,"quality")==256,"the high resolution grid remains opt-in");

  // 1. Atmospheric density across day, night, indoors, and rain.
  const float noonDry   = VolumetricLights::computeDensity(0.85f, 1.0f, 0.0f, 0.0f);
  const float nightDry  = VolumetricLights::computeDensity(-0.25f, 1.0f, 0.0f, 0.0f);
  const float nightRain = VolumetricLights::computeDensity(-0.25f, 1.0f, 1.0f, 1.0f);
  const float indoorDay = VolumetricLights::computeDensity(0.85f, 0.0f, 0.0f, 0.0f);
  const float indoorRain = VolumetricLights::computeDensity(0.85f, 0.0f, 1.0f, 1.0f);
  require(noonDry < nightDry * 0.10f, "clear noon density stays near-zero vs night mist");
  require(nightDry > 0.008f && nightDry < 0.025f, "night harbour mist density in physical range");
  require(nightRain > nightDry * 2.2f, "rain strongly boosts outdoor volumetric mist");
  require(indoorDay > noonDry * 10.0f && indoorDay < nightDry, "indoor smoke stays visible for real torches");
  require(std::abs(indoorRain - indoorDay) < indoorDay * 0.25f, "rain outside barely changes indoor air");

  // 1b. Static 2002 ambient bounce-fill lights are excluded while real flames, lanterns, hearths, and vivid magic glow.
  require(VolumetricLights::vobLightVolScale(false, true, false, false, false, 0.83f, 0.50f, 0.24f) == 1.0f,
          "flickering wall torch keeps full volumetric weight");
  require(VolumetricLights::vobLightVolScale(true, false, true, false, false, 1.0f, 0.59f, 0.28f) == 1.0f,
          "remastered cookie lantern keeps full weight");
  require(VolumetricLights::vobLightVolScale(true, false, false, false, true, 0.9f, 0.5f, 0.2f) == 1.0f,
          "hearth with PFX fire child keeps full weight");
  require(VolumetricLights::vobLightVolScale(true, false, false, false, false, 72.f/255.f, 88.f/255.f, 91.f/255.f) == 0.0f,
          "Xardas static cool-grey bounce filler excluded");
  require(VolumetricLights::vobLightVolScale(true, false, false, false, false, 244.f/255.f, 236.f/255.f, 208.f/255.f) == 0.0f,
          "DEMONTOWER_LIGHT_02 static pale ceiling filler excluded");
  require(VolumetricLights::vobLightVolScale(true, false, false, false, false, 0.10f, 0.35f, 0.95f) == 0.75f,
          "vivid static magic crystal keeps volumetric glow");

  // 2. Dual-lobe Henyey-Greenstein phase function: forward peak > backward, integrates to 1 over 4*pi.
  const float pFwd = VolumetricLights::dualPhase( 1.0f);
  const float p90  = VolumetricLights::dualPhase( 0.0f);
  const float pBwd = VolumetricLights::dualPhase(-1.0f);
  require(pFwd > p90 * 3.0f && p90 > pBwd, "forward Mie lobe dominates backward scattering");
  double sphereIntegral = 0.0;
  constexpr int N = 2000;
  for(int i = 0; i < N; ++i) {
    const double mu = -1.0 + (2.0 * (i + 0.5)) / N;
    sphereIntegral += double(VolumetricLights::dualPhase(float(mu))) * (2.0 * 3.14159265358979323846) * (2.0 / N);
    }
  require(std::abs(sphereIntegral - 1.0) < 0.01, "dual-lobe phase function normalized over 4*pi sphere");

  // 3. Equi-angular integral matches numerical quadrature of 1 / (D^2 + (t - tC)^2).
  const float D = 0.8f, tC = 4.0f, t0 = 1.0f, t1 = 7.5f;
  const float analytic = VolumetricLights::equiAngularIntegral(t0, t1, tC, D);
  double numeric = 0.0;
  for(int i = 0; i < 4000; ++i) {
    const double t = t0 + (t1 - t0) * (i + 0.5) / 4000.0;
    numeric += (t1 - t0) / 4000.0 / (double(D) * D + (t - tC) * (t - tC));
    }
  require(std::abs(double(analytic) - numeric) < 1e-3, "equi-angular integral matches quadrature");
  require(VolumetricLights::equiAngularIntegral(5.f, 2.f, 3.f, 1.f) == 0.f, "empty segment gives 0");

  // 4. Energy knee preserves low values and caps extreme overlapping torches cleanly at/below maxLum.
  require(VolumetricLights::compressLuminance(0.15f) == 0.15f, "below knee untouched");
  const float mid  = VolumetricLights::compressLuminance(1.0f);
  const float high = VolumetricLights::compressLuminance(10.0f);
  require(mid > VolumetricLights::DefaultKnee && mid < VolumetricLights::DefaultMaxLum,
          "overlapping torches smoothly compressed below maxLum");
  require(high >= mid && high <= VolumetricLights::DefaultMaxLum,
          "extreme overlapping torches asymptotically capped at maxLum");

  // 5. Switch parser.
  bool on = false;
  require(VolumetricLights::parseSwitch("on", on) && on && VolumetricLights::parseSwitch("0", on) && !on,
          "volfog switch parser");
  require(!VolumetricLights::parseSwitch("maybe", on), "reject invalid volfog switch");
  }

void volumetricCloudsMath() {
  // 1. Disabled vs fair weather vs heavy rain storm evaluation.
  const auto off   = VolumetricClouds::evaluate(false, 1.0f, 1.0f, -1.0f, 12000);
  const auto clear = VolumetricClouds::evaluate(true,  0.0f, 0.0f, -1.0f, 12000);
  const auto storm = VolumetricClouds::evaluate(true,  1.0f, 1.0f, -1.0f, 12000);
  require(off.cloudParams.w == 0.0f && off.cloudParams.z == 0.0f, "disabled clouds emit zero enabled flag");
  require(clear.cloudParams.w == 1.0f && storm.cloudParams.w == 1.0f, "enabled clouds set enabled flag");
  require(storm.cloudParams.x > clear.cloudParams.x + 0.35f, "storm raises cloud coverage strongly");
  require(storm.cloudParams.y > clear.cloudParams.y * 1.4f, "storm increases cloud extinction density");
  require(storm.cloudWind.z < clear.cloudWind.z - 200.f, "storm lowers cloud base altitude");
  require(storm.cloudWind.w == VolumetricClouds::TopHeightM, "cloud top stays fixed");

  // Explicit coverage override and residual post-rain wetness.
  const auto dense = VolumetricClouds::evaluate(true, 0.0f, 0.0f, 0.85f, 5000);
  require(std::abs(dense.cloudParams.x - 0.85f) < 1e-4f, "coverage override honoured exactly");
  require(dense.cloudParams.z > 0.2f, "overcast coverage override softens sky toward overcast");
  const auto damp = VolumetricClouds::evaluate(true, 0.0f, 1.0f, -1.0f, 5000);
  require(damp.cloudParams.z > 0.3f && damp.cloudParams.z < 0.6f, "post-rain wetness decays storm clouds smoothly");

  // Wind wrap preserves float32 precision over many hours on exact tile multiples.
  const auto longRun = VolumetricClouds::evaluate(true, 0.0f, 0.0f, -1.0f, 100000000ull);
  require(longRun.cloudWind.x >= 0.f && longRun.cloudWind.x < VolumetricClouds::WindWrapM, "wind X wraps cleanly");
  require(longRun.cloudWind.y >= 0.f && longRun.cloudWind.y < VolumetricClouds::WindWrapM, "wind Z wraps cleanly");

  // 2. Dual-lobe HG phase function: strong silver-lining peak and 4*pi normalization.
  const float pFwd = VolumetricClouds::dualPhase( 1.0f);
  const float p90  = VolumetricClouds::dualPhase( 0.0f);
  const float pBwd = VolumetricClouds::dualPhase(-1.0f);
  require(pFwd > p90 * 8.0f && pBwd > p90 * 0.5f, "dual-lobe HG gives crisp forward silver lining and back scatter");
  double sphereInt = 0.0;
  constexpr int N = 2000;
  for(int i = 0; i < N; ++i) {
    const double mu = -1.0 + (2.0 * (i + 0.5)) / N;
    sphereInt += double(VolumetricClouds::dualPhase(float(mu))) * (2.0 * 3.14159265358979323846) * (2.0 / N);
    }
  require(std::abs(sphereInt - 1.0) < 0.015, "cloud dual-lobe phase integrates to 1 over 4*pi sphere");

  // 3. 3-octave multi-scattering is brighter than single-scattering at optical depth 2.5 and decays monotonically.
  const float ms0   = VolumetricClouds::multiScatterLight(0.0f, 0.5f);
  const float msMid = VolumetricClouds::multiScatterLight(2.5f, 0.5f);
  const float msHi  = VolumetricClouds::multiScatterLight(8.0f, 0.5f);
  const float singleMid = std::exp(-2.5f) * VolumetricClouds::dualPhase(0.5f);
  require(ms0 > msMid && msMid > msHi && msHi > 0.0f, "multi-scattering decays monotonically with optical depth");
  require(msMid > singleMid * 1.8f, "multi-scattering lifts thick cloud interiors above dark single-scattering");

  // 4. Ground cloud shadow attenuation bounds, storm floor, and low-sun fade.
  require(VolumetricClouds::cloudShadowAttenuation(2.0f, 0.0f, -0.1f) == 1.0f, "no cloud shadow below horizon");
  require(VolumetricClouds::cloudShadowAttenuation(0.0f, 0.0f,  0.7f) == 1.0f, "clear sky leaves 100% sunlight");
  const float shClear = VolumetricClouds::cloudShadowAttenuation(2.5f, 0.0f, 0.7f);
  const float shStorm = VolumetricClouds::cloudShadowAttenuation(2.5f, 1.0f, 0.7f);
  const float shLow   = VolumetricClouds::cloudShadowAttenuation(2.5f, 0.0f, 0.05f);
  require(shClear >= 0.29f && shClear < 0.45f, "clear cumulus ground shadow stays readable without going pitch black");
  require(shStorm >= 0.15f && shStorm < shClear, "storm cloud shadow darkens direct sun further");
  require(shLow > shClear, "low grazing sun fades cloud shadows smoothly");

  // 5. Volumetric cloud god-ray (crepuscular shaft) multiplier.
  require(VolumetricClouds::cloudShaftFactor(0.95f, -0.05f, 0.3f) == 1.0f, "no cloud god-rays below horizon");
  const float shaftLit   = VolumetricClouds::cloudShaftFactor(0.95f, 0.25f, 1.0f);
  const float shaftShade = VolumetricClouds::cloudShaftFactor(0.95f, 0.25f, 0.30f);
  const float shaftSide  = VolumetricClouds::cloudShaftFactor(0.0f,  0.25f, 1.0f);
  require(shaftLit > 1.35f && shaftSide == 1.0f && shaftShade <= 0.31f,
          "sun-aligned cloud gaps boost crepuscular shafts while shadowed columns stay dark");

  // 6. Switch parser.
  bool on = false;
  require(VolumetricClouds::parseSwitch("on", on) && on && VolumetricClouds::parseSwitch("0", on) && !on,
          "clouds switch parser");
  require(!VolumetricClouds::parseSwitch("stormy", on), "reject invalid clouds switch");
  }

void waterShoreMath() {
  // 1. Switch parser & precedence.
  bool on = false;
  require(WaterShore::parseSwitch("on", on) && on, "shore switch on");
  require(WaterShore::parseSwitch("0", on) && !on, "shore switch 0");
  require(!WaterShore::parseSwitch("tidal", on), "reject invalid shore switch");
  require(WaterShore::resolveEnabled(true, 0) == false, "bench 0 overrides ini");
  require(WaterShore::resolveEnabled(false, 1) == true, "bench 1 overrides ini");

  // 2. Wetness::Push layout with shoreline parameters (as in wet_surface.frag).
  static_assert(sizeof(Wetness::Push) == 80, "Wetness::Push is 80 bytes (base + shore + waterfall spray capsule + water trace)");
  const auto p = Wetness::makePush(Wetness::State{}, 12345u, true, false, true, -6400.f, -6400.f, 1.f / 12800.f);
  require((p.flags & Wetness::FlagHasShore) != 0u, "shore flag packed in Wetness::Push");
  require(std::abs(p.shoreOriginX + 6400.f) < 1e-3f && std::abs(p.shoreInvExtent - 1.f / 12800.f) < 1e-7f,
          "shore origin & invExtent packed");

  // 3. Exact 2D point-to-triangle distance & sloped water elevation interpolation.
  const auto sea = WaterShore::makeTri({0.f, -200.f, 0.f}, {1000.f, -200.f, 0.f}, {0.f, -200.f, 1000.f});
  float wy = 0.f;
  require(WaterShore::pointToTriDist2D(200.f, 200.f, sea, wy) == 0.f && std::abs(wy + 200.f) < 1e-3f,
          "inside sea triangle -> dist 0 and exact Y");
  const float dOut = WaterShore::pointToTriDist2D(-150.f, 200.f, sea, wy);
  require(std::abs(dOut - 150.f) < 1e-3f && std::abs(wy + 200.f) < 1e-3f,
          "outside sea edge -> exact Euclidean distance and edge Y");

  // Sloping river triangle from y=500 at x=0 down to y=400 at x=1000.
  const auto river = WaterShore::makeTri({0.f, 500.f, 0.f}, {1000.f, 400.f, 0.f}, {0.f, 500.f, 400.f});
  require(WaterShore::pointToTriDist2D(500.f, 100.f, river, wy) == 0.f && std::abs(wy - 450.f) < 1e-2f,
          "sloped river interpolates exact barycentric waterY");

  // 4. World-grid origin snapping (stillness across sub-cell camera moves).
  float ox0 = 0.f, oz0 = 0.f, ox1 = 0.f, oz1 = 0.f;
  WaterShore::snapOrigin(120.f, -340.f, ox0, oz0);
  WaterShore::snapOrigin(185.f, -310.f, ox1, oz1);
  require(ox0 == ox1 && oz0 == oz1, "sub-meter camera move keeps exact snapped shore grid origin");

  // 5. Rasterizer: empty -> false; sea + upland pond -> distinct exact elevations & sentinel isolation.
  std::vector<float> rg;
  require(!WaterShore::rasterize({}, 0.f, 0.f, rg), "empty triangle list yields inactive shore grid");

  const auto pond = WaterShore::makeTri({4000.f, 1200.f, 4000.f}, {5000.f, 1200.f, 4000.f}, {4000.f, 1200.f, 5000.f});
  require(WaterShore::rasterize({sea, pond}, -1000.f, -1000.f, rg), "sea + upland pond rasterizes");
  require(rg.size() == size_t(WaterShore::GridSize) * size_t(WaterShore::GridSize) * 2u, "RG32F grid size");

  auto sampleCell = [&](float wx, float wz) -> std::pair<float, float> {
    const int ix = int(std::floor((wx - (-1000.f)) / WaterShore::CellSizeCm));
    const int iz = int(std::floor((wz - (-1000.f)) / WaterShore::CellSizeCm));
    const size_t idx = (size_t(iz) * size_t(WaterShore::GridSize) + size_t(ix)) * 2u;
    return {rg[idx], rg[idx + 1u]};
    };

  const auto cSeaIn   = sampleCell(250.f, 250.f);
  const auto cSeaEdge = sampleCell(-150.f, 250.f);
  const auto cPondIn  = sampleCell(4250.f, 4250.f);
  const auto cInland  = sampleCell(2500.f, 2500.f);
  require(cSeaIn.second == 0.f && std::abs(cSeaIn.first + 200.f) < 1e-3f, "sea interior texel");
  require(cSeaEdge.second > 100.f && cSeaEdge.second < 200.f && std::abs(cSeaEdge.first + 200.f) < 1e-3f,
          "shore texel 1.5 m outside sea records waterY and exact dist");
  require(cPondIn.second == 0.f && std::abs(cPondIn.first - 1200.f) < 1e-3f,
          "upland pond keeps independent +1200 cm elevation");
  require(cInland.second >= WaterShore::EmptyDistCm * 0.5f, "far inland texel stays sentinel empty");
  }

void motionBlurMath() {
  // 1. Switch, mode, and strength parsing (INI / env / bench).
  MotionBlur::Mode mode = MotionBlur::Mode::Off;
  float            str  = 0.f;
  require(MotionBlur::parseSwitch("on", mode, str) && mode == MotionBlur::Mode::Full && std::abs(str - 1.f) < 1e-6f, "mb on");
  require(MotionBlur::parseSwitch("1", mode, str) && mode == MotionBlur::Mode::Full && std::abs(str - 1.f) < 1e-6f, "mb 1");
  require(MotionBlur::parseSwitch("full", mode, str) && mode == MotionBlur::Mode::Full && std::abs(str - 1.f) < 1e-6f, "mb full");
  require(MotionBlur::parseSwitch("object", mode, str) && mode == MotionBlur::Mode::Object && std::abs(str - 1.f) < 1e-6f, "mb object");
  require(MotionBlur::parseSwitch("per-object", mode, str) && mode == MotionBlur::Mode::Object && std::abs(str - 1.f) < 1e-6f, "mb per-object");
  require(MotionBlur::parseSwitch("off", mode, str) && mode == MotionBlur::Mode::Off && str == 0.f, "mb off");
  require(MotionBlur::parseSwitch("0", mode, str) && mode == MotionBlur::Mode::Off && str == 0.f, "mb 0");
  require(MotionBlur::parseSwitch("0.5", mode, str) && mode == MotionBlur::Mode::Full && std::abs(str - 0.5f) < 1e-6f, "mb float 0.5");
  require(MotionBlur::parseSwitch("1.75", mode, str) && mode == MotionBlur::Mode::Full && std::abs(str - 1.75f) < 1e-6f, "mb float 1.75");
  require(MotionBlur::parseSwitch("0.0", mode, str) && mode == MotionBlur::Mode::Off && str == 0.f, "mb 0.0 disables");
  require(MotionBlur::parseSwitch("5.0", mode, str) && mode == MotionBlur::Mode::Full && std::abs(str - 2.5f) < 1e-6f, "mb upper clamp 2.5");
  require(!MotionBlur::parseSwitch("bogus", mode, str), "mb invalid string rejected");
  require(!MotionBlur::parseSwitch("-1", mode, str), "mb negative rejected");
  require(MotionBlur::cameraWeight(MotionBlur::Mode::Full) == 1.f, "mb full cameraWeight=1");
  require(MotionBlur::cameraWeight(MotionBlur::Mode::Object) == 0.f, "mb object cameraWeight=0");
  require(MotionBlur::cameraWeight(MotionBlur::Mode::Off) == 0.f, "mb off cameraWeight=0");

  // 1b. Per-Object Only velocity combination (Galilean invariance + zero mouse-flick smear).
  const auto vStaticPan = MotionBlur::combineVelocity({40.f, 0.f}, {0.f, 0.f}, 0.f);
  require(std::hypot(vStaticPan.x, vStaticPan.y) == 0.f, "object mode: static world stays sharp on camera pan");
  const auto vSwordStillCam = MotionBlur::combineVelocity({0.f, 0.f}, {35.f, -10.f}, 0.f);
  require(std::abs(vSwordStillCam.x - 35.f) < 1e-4f && std::abs(vSwordStillCam.y + 10.f) < 1e-4f,
          "object mode: melee sword with still camera keeps full velocity");
  const auto vTrackedTorso = MotionBlur::combineVelocity({10.f, 0.f}, {-10.f, 0.f}, 0.f);
  require(std::hypot(vTrackedTorso.x, vTrackedTorso.y) < 1e-5f,
          "object mode: 3rd-person tracked hero torso stays sharp (Galilean invariance)");
  const auto vSwingingFoot = MotionBlur::combineVelocity({10.f, 0.f}, {-18.f, 0.f}, 0.f);
  require(std::abs(vSwingingFoot.x + 8.f) < 1e-4f && std::abs(vSwingingFoot.y) < 1e-4f,
          "object mode: 3rd-person swinging foot blurs by true on-screen speed (-8 px)");
  const auto vSlowNpcFlick = MotionBlur::combineVelocity({40.f, 0.f}, {1.f, 0.f}, 0.f);
  require(std::abs(std::hypot(vSlowNpcFlick.x, vSlowNpcFlick.y) - 1.f) < 1e-4f,
          "object mode: slow NPC during 40 px mouse flick capped to its own 1 px speed");
  const auto vFullMode = MotionBlur::combineVelocity({12.f, -3.f}, {-4.f, 7.f}, 1.f);
  require(std::abs(vFullMode.x - 8.f) < 1e-5f && std::abs(vFullMode.y - 4.f) < 1e-5f,
          "full mode: exact sum mvCam + mvObj");

  // 2. Resolution-invariant max radius, tile size, and tile grid rounding.
  require(std::abs(MotionBlur::maxRadiusPx(720)  - 13.f) < 1e-5f, "mb radius 720p");
  require(std::abs(MotionBlur::maxRadiusPx(1080) - 20.f) < 1e-5f, "mb radius 1080p");
  require(std::abs(MotionBlur::maxRadiusPx(1440) - 27.f) < 1e-5f, "mb radius 1440p");
  require(std::abs(MotionBlur::maxRadiusPx(2160) - 40.f) < 1e-5f, "mb radius 4K");
  require(MotionBlur::maxRadiusPx(240)  == 12.f, "mb radius lower clamp");
  require(MotionBlur::maxRadiusPx(4320) == 40.f, "mb radius upper clamp");

  require(MotionBlur::tileSizePx(720)       == 14u, "mb tile 720p native");
  require(MotionBlur::tileSizePx(1080)      == 21u, "mb tile 1080p native");
  require(MotionBlur::tileSizePx(1440)      == 28u, "mb tile 1440p native");
  require(MotionBlur::tileSizePx(2160)      == 32u, "mb tile 4K clamped 32");
  require(MotionBlur::tileSizePx(720, 1440) == 15u, "mb tile TAAU 720p->1440p covers 27px max radius (15*2=30 >= 27)");

  const auto g1080 = MotionBlur::tileGridSize(1920, 1080, 20);
  require(g1080.w == 96u && g1080.h == 54u, "mb exact tile grid 1080p");
  const auto g720 = MotionBlur::tileGridSize(1280, 720, 13);
  require(g720.w == 99u && g720.h == 56u, "mb rounded-up tile grid 720p");

  // 3. Frame-rate-independent 180-degree shutter normalization across 30..120 FPS.
  const float s60  = MotionBlur::evaluateHalfShutterScale(1.f / 60.f, 1.f);
  const float s120 = MotionBlur::evaluateHalfShutterScale(1.f / 120.f, 1.f);
  const float s30  = MotionBlur::evaluateHalfShutterScale(1.f / 30.f, 1.f);
  const float s15  = MotionBlur::evaluateHalfShutterScale(1.f / 15.f, 1.f);
  const float s240 = MotionBlur::evaluateHalfShutterScale(1.f / 240.f, 1.f);
  require(std::abs(s60  - 0.25f)  < 1e-5f, "60 fps half-shutter = 0.25 (180 deg)");
  require(std::abs(s120 - 0.50f)  < 1e-5f, "120 fps half-shutter = 0.50 (constant exposure)");
  require(std::abs(s30  - 0.125f) < 1e-5f, "30 fps half-shutter = 0.125 (constant exposure)");
  require(std::abs(s15  - 0.0625f)< 1e-5f, "15 fps half-shutter clamps at 0.25x");
  require(std::abs(s240 - 0.50f)  < 1e-5f, "240 fps half-shutter clamps at 2.0x");
  // Same physical velocity (600 px/s -> 10 px @ 60fps, 5 px @ 120fps, 20 px @ 30fps) yields identical half-blur!
  require(std::abs(10.f * s60 - 5.f * s120) < 1e-4f, "60 vs 120 fps identical streak length");
  require(std::abs(10.f * s60 - 20.f * s30) < 1e-4f, "60 vs 30 fps identical streak length");
  require(MotionBlur::evaluateHalfShutterScale(1.f / 60.f, 0.f) == 0.f, "zero strength disables");
  require(std::abs(MotionBlur::evaluateHalfShutterScale(0.f, 1.f) - 0.25f) < 1e-5f, "zero dt falls back to 60 fps");

  // 4. Depth-aware reconstruction weights (zero background bleed onto sharp foreground; foreground spills onto background).
  const float wBgOntoStillFg = MotionBlur::sampleWeight(4.f, 200.f, 500.f, 0.f, 12.f);
  require(wBgOntoStillFg == 0.f, "fast background never bleeds onto stationary foreground pillar/hero");

  const float wFgOntoStillBg = MotionBlur::sampleWeight(4.f, 500.f, 200.f, 0.f, 12.f);
  require(wFgOntoStillBg > 0.5f && wFgOntoStillBg < 1.f, "fast foreground blurs smoothly over stationary background");

  const float wBgBehindMovingFg = MotionBlur::sampleWeight(4.f, 200.f, 500.f, 12.f, 0.f);
  require(wBgBehindMovingFg > 0.5f, "moving foreground becomes semi-transparent revealing static background");

  const float wPanWall = MotionBlur::sampleWeight(5.f, 500.f, 505.f, 12.f, 12.f);
  require(wPanWall > 2.f, "co-moving surface at matching depth receives full smooth cylinder+cone weight");

  const float wPanEdge = MotionBlur::sampleWeight(5.f, 4000.f, 600.f, 20.f, 20.f);
  require(wPanEdge > 2.f, "co-moving depth silhouette stays continuous without hard step cutoff");
  }

void landscapeBlendMath() {
  using namespace LandscapeBlend;
  // 1. Mode parsing & resolution
  Mode m = Mode::Off;
  require(parseMode("1", m) && m == Mode::Full, "lb parse 1 -> Full");
  require(parseMode("on", m) && m == Mode::Full, "lb parse on -> Full");
  require(parseMode("0", m) && m == Mode::Off, "lb parse 0 -> Off");
  require(parseMode("off", m) && m == Mode::Off, "lb parse off -> Off");
  require(parseMode("cliff", m) && m == Mode::CliffOnly, "lb parse cliff -> CliffOnly");
  require(parseMode("seam", m) && m == Mode::SeamOnly, "lb parse seam -> SeamOnly");
  require(!parseMode("bogus", m), "lb rejects invalid mode");
  require(resolveMode(Mode::Full, -1) == Mode::Full, "lb unset bench keeps ini");
  require(resolveMode(Mode::Full, int(Mode::Off)) == Mode::Off, "lb bench overrides ini");
  require(cliffEnabled(Mode::Full) && seamEnabled(Mode::Full), "lb Full enables both");
  require(cliffEnabled(Mode::CliffOnly) && !seamEnabled(Mode::CliffOnly), "lb CliffOnly enables cliff only");
  require(!cliffEnabled(Mode::SeamOnly) && seamEnabled(Mode::SeamOnly), "lb SeamOnly enables seam only");
  require(!cliffEnabled(Mode::Off) && !seamEnabled(Mode::Off), "lb Off disables both");

  // 2. Material classifier: natural terrain vs strict architecture/water/vegetation exclusions
  const auto earth = asset::MaterialGroup::EARTH;
  const auto stone = asset::MaterialGroup::STONE;
  const auto water = asset::MaterialGroup::WATER;
  require(classify("NW_NATURE_STEIN_03.TGA", stone)       == Class::Rock,      "STEIN_03 -> Rock");
  require(classify("NW_NATURE_STEIN_07", stone)           == Class::Rock,      "STEIN_07 -> Rock");
  require(classify("NW_NATURE_DARKWOOD_FELS_01", stone)   == Class::Rock,      "DARKWOOD_FELS -> Rock");
  require(classify("S:TROLLCAVE04_CAVEWALL_01", stone)    == Class::Rock,      "cave room CAVEWALL -> Rock");
  require(classify("OW_SURFACE_MOUNTAIN_01", stone)       == Class::Rock,      "MOUNTAIN -> Rock");
  require(classify("NW_NATURE_STEIN_02.TGA", stone)       == Class::RockStrip,     "STEIN_02 -> RockStrip");
  require(classify("NW_NATURE_STEIN_04", stone)           == Class::RockStripBoth, "STEIN_04 -> RockStripBoth");
  require(classify("NW_NATURE_PATH_06.TGA", earth)        == Class::Path,      "PATH_06 -> Path");
  require(classify("NW_NATURE_ACKER_01", earth)           == Class::Path,      "ACKER plowed field -> Path");
  require(classify("NW_NATURE_SEESTRAND_01", earth)       == Class::Path,      "SEESTRAND -> Path");
  require(classify("NW_NATURE_WALDBODEN_03.TGA", earth)   == Class::Ground,    "WALDBODEN_03 -> Ground");
  require(classify("NW_NATURE_DARKWOOD_BODEN_01", earth)  == Class::Ground,    "DARKWOOD_BODEN -> Ground");
  require(classify("NW_NATURE_GRASS_01", earth)           == Class::Ground,    "GRASS_01 -> Ground");
  require(classify("NW_NATURE_SAND_01", earth)            == Class::Ground,    "SAND_01 -> Ground");

  // Man-made architecture, cobbles, interiors, water, vegetation MUST be untouched (Class::None).
  require(classify("NW_CITY_PFLASTER_01", stone)          == Class::None, "city cobbles -> None");
  require(classify("NW_CITY_STONEWALL_02", stone)         == Class::None, "city wall -> None");
  require(classify("NW_NATURE_OLDSTONEPATH_01", stone)    == Class::None, "old stone path -> None");
  require(classify("NW_HARBOUR_PLANK_01", earth)          == Class::None, "harbour planks -> None");
  require(classify("NW_MONASTERY_WALL_01", stone)         == Class::None, "monastery wall -> None");
  require(classify("S:CITYHAUS01_STEIN_03", stone)        == Class::None, "house interior room -> None");
  require(classify("NW_BRIDGE_STONE_01", stone)           == Class::None, "stone bridge -> None");
  require(classify("NW_NATURE_TREE_04", earth)            == Class::None, "tree canopy -> None");
  require(classify("NW_NATURE_WATER_01", water)           == Class::None, "water -> None");
  require(classify("NW_NATURE_STEIN_03", water)           == Class::None, "water group -> None");

  // 3. Deterministic tile periods & metadata packing roundtrip
  require(tilePeriodCm(Class::Rock, "NW_NATURE_STEIN_07") == 1150u, "distant mountain 11.5m");
  require(tilePeriodCm(Class::Rock, "NW_NATURE_STEIN_03") == 520u,  "near cliff 5.2m");
  require(tilePeriodCm(Class::Rock, "CAVEWALL_01")        == 420u,  "cavewall 4.2m");
  require(tilePeriodCm(Class::Ground, "NW_NATURE_WALDBODEN_03") == 400u, "meadow 4.0m");
  const uint32_t meta = packMeta(Class::Rock, 137u, 520u);
  require(unpackClass(meta) == Class::Rock && unpackMatKey(meta) == 137u && unpackTileCm(meta) == 520u,
          "packMeta roundtrip");
  require(packMeta(Class::None, 137u, 520u) == 0u, "None packs to 0");

  // 4. Height-blend exact endpoint preservation & symmetry
  for(float hA : {0.f, 0.25f, 0.5f, 0.85f, 1.f}) {
    for(float hB : {0.f, 0.25f, 0.5f, 0.85f, 1.f}) {
      require(heightBlendWeight(hA, hB, 0.f) == 0.f, "w=0 always gives exact 0");
      require(heightBlendWeight(hA, hB, 1.f) == 1.f, "w=1 always gives exact 1");
      for(float w : {0.1f, 0.25f, 0.5f, 0.75f, 0.9f}) {
        const float fwd = heightBlendWeight(hA, hB, w);
        const float rev = heightBlendWeight(hB, hA, 1.f - w);
        require(std::abs((fwd + rev) - 1.f) < 1e-5f, "heightBlendWeight exact symmetry");
        }
      }
    }
  require(heightBlendWeight(0.2f, 0.9f, 0.5f) > 0.95f, "raised B dominates at w=0.5");
  require(heightBlendWeight(0.9f, 0.2f, 0.5f) < 0.05f, "raised A dominates at w=0.5");
  require(std::abs(heightBlendWeight(0.5f, 0.5f, 0.5f) - 0.5f) < 1e-5f, "equal heights give 0.5 at w=0.5");

  // 5. 3D seam grid packing & nearestSeam query (symmetric, asymmetric, negative wrap, 3D Y isolation, tie-break)
  const auto emptyGrid = packSeamGrid({});
  require(!nearestSeam(emptyGrid, Vec3(0, 0, 0), 1u, Class::Ground).found, "empty grid returns not found");

  std::vector<SeamSeg> segs;
  // Symmetric Ground(mat 1, bucket 10) <-> Rock(mat 2, bucket 20) along X=[-200..200], Y=100, Z=0
  segs.push_back({-200.f, 100.f, 0.f, 200.f, 100.f, 0.f, 10u, 20u, 1u, 2u, Class::Ground, Class::Rock});
  // Asymmetric Ground(mat 1, bucket 10) <-> Path(mat 3, bucket 30) along negative coords X=[-12500..-12100], Y=0, Z=-8000
  segs.push_back({-12500.f, 0.f, -8000.f, -12100.f, 0.f, -8000.f, 10u, 30u, 1u, 3u, Class::Ground, Class::Path});
  // Triple junction at (500, 0, 500): Path(mat 3) touches both Ground(mat 4) and Rock(mat 2)
  segs.push_back({500.f, 0.f, 500.f, 700.f, 0.f, 500.f, 30u, 40u, 3u, 4u, Class::Path, Class::Ground});
  segs.push_back({500.f, 0.f, 500.f, 500.f, 0.f, 700.f, 30u, 20u, 3u, 2u, Class::Path, Class::Rock});

  constexpr uint16_t field = MaxMatKey+1u;
  require(needsSeam(Class::None,field,Class::None,0) && needsSeam(Class::Path,0,Class::Rock,field) &&
          needsSeam(Class::Rock,field,Class::Rock,field+1) && !needsSeam(Class::Rock,field,Class::Rock,field) &&
          !needsSeam(Class::Ground,1,Class::Path,0), "flat neighbors constrain relief without opting into color blending");
  const SeamSeg edge{100,0,100,200,0,100,10,20,field,0,Class::Rock,Class::None};
  const std::vector<SeamSeg> contacts(MaxBinEntries+1u,edge);
  const auto grid = packSeamGrid(segs,contacts);
  const size_t table = grid[3];
  require(table>0 && table+2<grid.size() && grid[2]==segs.size() &&
          grid[table+2]-grid[table+1]==7u*contacts.size() && grid.at(grid[table+1])==field,
          "all geometry contacts must survive a full bin without consuming color seams");
  // Query Ground side 40 cm from Ground<->Rock seam
  const auto hG = nearestSeam(grid, Vec3(0.f, 100.f, 40.f), 1u, Class::Ground);
  require(hG.found && hG.symmetric && hG.otherBucket == 20u && hG.otherCls == Class::Rock &&
          std::abs(hG.distCm - 40.f) < 0.01f, "Ground finds symmetric Rock seam");
  // Query Rock side 40 cm from Ground<->Rock seam
  const auto hR = nearestSeam(grid, Vec3(0.f, 100.f, -40.f), 2u, Class::Rock);
  require(hR.found && hR.symmetric && hR.otherBucket == 10u && hR.otherCls == Class::Ground &&
          std::abs(hR.distCm - 40.f) < 0.01f, "Rock finds symmetric Ground seam");
  // 3D Y isolation: 5 m above the seam (same XZ!) must NOT match within 160 cm
  const auto hAbove = nearestSeam(grid, Vec3(0.f, 600.f, 0.f), 1u, Class::Ground);
  require(!hAbove.found, "3D Y separation prevents cliff/bridge bleed");
  // Negative-coordinate asymmetric Path <-> Ground seam: Path finds Ground, Ground skips Path
  const auto hPath = nearestSeam(grid, Vec3(-12300.f, 0.f, -7965.f), 3u, Class::Path);
  require(hPath.found && !hPath.symmetric && hPath.otherBucket == 10u && hPath.otherCls == Class::Ground &&
          std::abs(hPath.distCm - 35.f) < 0.01f, "Path finds asymmetric Ground seam in negative coords");
  const auto hGroundSkip = nearestSeam(grid, Vec3(-12300.f, 0.f, -8035.f), 1u, Class::Ground);
  require(!hGroundSkip.found, "Ground skips asymmetric Path seam");
  // Deterministic triple-junction tie-break (prefers smaller matKey = 2 over 4 at equal dist=0)
  const auto hTriple = nearestSeam(grid, Vec3(500.f, 0.f, 500.f), 3u, Class::Path);
  require(hTriple.found && hTriple.otherMatKey == 2u && hTriple.otherBucket == 20u,
          "triple-junction tie-break is deterministic");
  }

// Procedural PBR waterfalls, basin clustering, mist quad synthesis & wet spray capsule (waterfalls.h/.cpp).
void waterfallsMath() {
  // 1. Material/texture classification across Gothic II worlds (body, hit-surface, rock splash, collision skip).
  require(Waterfalls::classify("OWODWFALL_WATERFALL_01", "OWODWFALL_A0.TGA") == Waterfalls::Kind::Body,
          "Xardas waterfall classified as Body");
  require(Waterfalls::classify("NW_NATURE_LAKE01_WATERFALL_01", "OWODWFALL_A0.TGA") == Waterfalls::Kind::Body,
          "Lake waterfall classified as Body");
  require(Waterfalls::classify("OWODWFALL_A0", "OWODWFALL_A0.TGA") == Waterfalls::Kind::Body,
          "OldWorld/Addon waterfall classified as Body");
  require(Waterfalls::classify("OWODWFALL_A0_COLLISION", "OWODWFALL_A0.TGA") == Waterfalls::Kind::None,
          "collision waterfall mesh excluded");
  require(Waterfalls::classify("OWODWFALL_HITSURFACE_A0", "OWODWFALL_HITSURFACE_A0.TGA") == Waterfalls::Kind::HitSurface,
          "plunge-pool collar classified as HitSurface");
  require(Waterfalls::classify("OWODWFALL_STONE_A0.TGA", "OWODWFALL_STONE_A0.TGA") == Waterfalls::Kind::StoneSplash,
          "rock splash decal classified as StoneSplash");
  require(Waterfalls::classify("NW_MISC_WATERFALL_SURROUNDING_01", "NW_MISC_WATERFALL_SURROUNDING_01.TGA") == Waterfalls::Kind::None,
          "cliff rock texture around waterfall stays solid rock");
  require(Waterfalls::classify("NW_MISC_WATERFALL_MOSS_01", "NW_MISC_WATERFALL_MOSS_01.TGA") == Waterfalls::Kind::None,
          "moss around waterfall stays solid");

  // 2. Switch & override resolution.
  bool on = false;
  require(Waterfalls::parseSwitch("on", on) && on, "waterfall switch on");
  require(Waterfalls::parseSwitch("0", on) && !on, "waterfall switch 0");
  require(!Waterfalls::parseSwitch("cascade", on), "reject invalid waterfall switch");
  require(Waterfalls::resolveEnabled(true, 0) == false, "bench 0 overrides ini");
  require(Waterfalls::resolveEnabled(false, 1) == true, "bench 1 overrides ini");

  // 3. Basin clustering separates twin streams across a rock pillar and distant falls cleanly.
  std::vector<Waterfalls::TriSample> samples;
  // Left stream (Gothic CW normal points into cliff -Z, so outward flow is +Z).
  samples.push_back({{30400.f, 5200.f, -23750.f}, {0.f, 0.05f, -0.998f}, 30250.f, 30550.f, -23800.f, -23700.f, 4000.f, 6300.f, 50000.f, Waterfalls::Kind::Body});
  samples.push_back({{30400.f, 4080.f, -23600.f}, {0.f, 0.12f, -0.992f}, 30250.f, 30550.f, -23650.f, -23550.f, 3980.f, 4220.f, 20000.f, Waterfalls::Kind::HitSurface});
  // Right stream 8 m aside (separate mist/ring emitter, merged into one wet-rock spray capsule).
  samples.push_back({{31200.f, 5100.f, -23750.f}, {0.f, 0.08f, -0.996f}, 31050.f, 31350.f, -23800.f, -23700.f, 4000.f, 6200.f, 50000.f, Waterfalls::Kind::Body});
  samples.push_back({{31200.f, 4080.f, -23600.f}, {0.f, 0.10f, -0.995f}, 31050.f, 31350.f, -23650.f, -23550.f, 3980.f, 4220.f, 20000.f, Waterfalls::Kind::HitSurface});
  // Separate waterfall 150 m away.
  samples.push_back({{45000.f, 3500.f, -27000.f}, {-0.8f, 0.1f, -0.59f}, 44900.f, 45100.f, -27100.f, -26900.f, 2700.f, 5300.f, 40000.f, Waterfalls::Kind::Body});

  const auto basins = WaterfallSystem::buildBasins(samples);
  require(basins.size() == 3u, "twin streams + distant waterfall produce 3 distinct basins");
  require(basins[0].baseCenter.y <= 4000.f && basins[0].topCenter.y >= 6200.f,
          "basin 0 preserves plunge base Y and cliff top Y");
  require(basins[0].outDir.z > 0.95f, "basin 0 outward normal points away from cliff (+Z)");

  // 4. Mist & plunge-pool quad synthesis: active nearby (all 5 3D layers across twin streams), zero far away.
  std::vector<Waterfalls::MistQuad> quads;
  WaterfallSystem::buildMistQuads(basins, {30800.f, 4500.f, -21500.f}, quads);
  require(!quads.empty() && quads.size() <= WaterfallSystem::MaxQuads, "nearby waterfall generates mist & ring quads");
  int rings = 0, mist = 0, spray = 0, boil = 0, veils = 0;
  for(const auto& q : quads) {
    if(q.mode == 0u) ++mist;
    else if(q.mode == 1u) ++rings;
    else if(q.mode == 2u) ++spray;
    else if(q.mode == 3u) ++boil;
    else if(q.mode == 4u) ++veils;
    }
  require(rings >= 4 && mist >= 20 && spray >= 18 && boil >= 18 && veils >= 16,
          "twin streams each spawn plunge collars, boiling cauldron, cascade veils, ballistic spray, and airy mist");

  WaterfallSystem::buildMistQuads(basins, {0.f, 0.f, 0.f}, quads);
  require(quads.empty(), "far away camera spawns zero mist quads (0.000 ms)");

  // 5. Nearest plunge zones feed lake wave turbulence, curtain free-fall kinematics (topY) & lacy foam in mainWater.
  std::array<Tempest::Vec4, WaterfallSystem::MaxPlunges> plunges = {}, pDirs = {};
  WaterfallSystem::nearestPlunges(basins, {30800.f, 4500.f, -21500.f}, plunges, pDirs);
  require(plunges[0].w >= 240.f && plunges[1].w >= 240.f && plunges[2].w == 0.f,
          "nearby twin waterfall fills exactly 2 active lake plunge zones");
  require(pDirs[0].z > 0.9f && pDirs[0].y >= 6200.f && pDirs[0].w > 0.9f,
          "plunge flow direction, crest topY & active weight match outward flow");
  WaterfallSystem::nearestPlunges(basins, {0.f, 0.f, 0.f}, plunges, pDirs);
  require(plunges[0].w == 0.f, "distant camera zeroes lake plunge zones (0.000 ms)");

  // 5b. GPU physics emitter spans match active nearby basins and clamp to real stream width.
  std::vector<Waterfalls::EmitterSpan> emitters;
  WaterfallSystem::buildEmitters(basins, {30800.f, 4500.f, -21500.f}, emitters);
  require(emitters.size() == 2u, "nearby twin streams produce 2 GPU physics emitter spans");
  require(emitters[0].topCenterWidth[1] >= 6200.f && emitters[0].baseCenterH[3] >= 2000.f &&
          emitters[0].topCenterWidth[3] >= 65.f && emitters[0].outDirWeight[1] >= emitters[0].topCenterWidth[3] &&
          emitters[0].outDirWeight[2] > 0.95f,
          "emitter span preserves crest topY, fall height, separate top/base widths & outward dir");
  WaterfallSystem::buildEmitters(basins, {0.f, 0.f, 0.f}, emitters);
  require(emitters.empty(), "far camera produces zero GPU physics emitters (0.000 ms)");

  // 6. Nearest wet spray capsule merges sibling twin streams into one cohesive wet cliff zone.
  const auto nearCap = WaterfallSystem::nearestSprayCapsule(basins, {30800.f, 4500.f, -21500.f});
  require(nearCap.bottom[3] >= 900.f && nearCap.top[3] > 0.9f, "nearby twin waterfall activates wide wet spray capsule");
  require(std::abs(nearCap.bottom[0] - 30800.f) < 50.f, "twin spray capsule centers between both streams");
  const auto farCap  = WaterfallSystem::nearestSprayCapsule(basins, {0.f, 0.f, 0.f});
  require(farCap.bottom[3] == 0.f && farCap.top[3] == 0.f, "distant camera disables wet spray capsule");

  // 7. 6-way FLIP flipbook switches, push-constant size, directional lighting & cell-clamped UV math.
  static_assert(sizeof(Waterfalls::FlipbookPush) == 16u, "FlipbookPush must match 16-byte std430");
  require(Waterfalls::resolveFlipbookEnabled(true, 0) == false, "flipbook bench 0 overrides ini");
  require(Waterfalls::resolveFlipbookEnabled(false, 1) == true, "flipbook bench 1 overrides ini");
  const Tempest::Vec3 pos3(0.9f, 0.8f, 0.7f);
  const Tempest::Vec3 neg3(0.2f, 0.3f, 0.4f);
  require(std::abs(Waterfalls::evalSixWay({ 1.f, 0.f, 0.f}, pos3, neg3) - 0.9f) < 1e-4f, "+X selects pos.r");
  require(std::abs(Waterfalls::evalSixWay({ 0.f, 1.f, 0.f}, pos3, neg3) - 0.8f) < 1e-4f, "+Y selects pos.g");
  require(std::abs(Waterfalls::evalSixWay({ 0.f, 0.f, 1.f}, pos3, neg3) - 0.7f) < 1e-4f, "+Z selects pos.b");
  require(std::abs(Waterfalls::evalSixWay({-1.f, 0.f, 0.f}, pos3, neg3) - 0.2f) < 1e-4f, "-X selects neg.r");
  require(std::abs(Waterfalls::evalSixWay({ 0.f,-1.f, 0.f}, pos3, neg3) - 0.3f) < 1e-4f, "-Y selects neg.g");
  require(std::abs(Waterfalls::evalSixWay({ 0.f, 0.f,-1.f}, pos3, neg3) - 0.4f) < 1e-4f, "-Z selects neg.b (back-SSS)");
  require(std::abs(Waterfalls::evalSixWay({ 0.f, 0.f, 0.f}, pos3, neg3) - 0.0f) < 1e-4f, "zero vector returns 0");
  // Cell border clamping keeps warped optical-flow UVs strictly inside cell [0.5/256 .. 255.5/256] (zero seam bleed!).
  const auto uvLo = Waterfalls::flipbookCellUv(9u, 8u, 8u, -0.5f, -0.5f, 256u);
  const auto uvHi = Waterfalls::flipbookCellUv(9u, 8u, 8u,  1.5f,  1.5f, 256u);
  require(uvLo.x > 1.f / 8.f && uvLo.y > 1.f / 8.f, "low clamped UV stays strictly inside cell (1,1)");
  require(uvHi.x < 2.f / 8.f && uvHi.y < 2.f / 8.f, "high clamped UV stays strictly inside cell (1,1)");
  const auto uvWrap = Waterfalls::flipbookCellUv(64u, 8u, 8u, 0.5f, 0.5f, 256u);
  require(std::abs(uvWrap.x - 0.5f / 8.f) < 1e-4f && std::abs(uvWrap.y - 0.5f / 8.f) < 1e-4f,
          "frame 64 wraps seamlessly to frame 0");
  }

void foliageAutoMath() {
  using C = FoliageAuto::Class;

  // Deciduous trees, branches, crowns, palms
  require(FoliageAuto::classify("", "NW_NATURE_BRANCH_01.TGA") == C::TreeLeaf, "branch -> TreeLeaf");
  require(FoliageAuto::classify("", "NW_NATURE_LEAVE_02.TGA") == C::TreeLeaf, "leave -> TreeLeaf");
  require(FoliageAuto::classify("", "NW_NATURE_LEAVES_02.TGA") == C::TreeLeaf, "leaves -> TreeLeaf");
  require(FoliageAuto::classify("", "NW_NATURE_TREE_04_ROUND.TGA") == C::TreeLeaf, "nature tree -> TreeLeaf");
  require(FoliageAuto::classify("", "MOWOTREETOP03.TGA") == C::TreeLeaf, "mowo treetop -> TreeLeaf");
  require(FoliageAuto::classify("", "NW_SEQ_NATURE_PALM_01.TGA") == C::TreeLeaf, "palm -> TreeLeaf");
  require(FoliageAuto::classify("", "OW_NATURE_BIGTREE_01.TGA") == C::TreeLeaf, "ow bigtree -> TreeLeaf");
  require(FoliageAuto::classify("", "PCODWATREE04.TGA") == C::TreeLeaf, "swamp tree -> TreeLeaf");

  // Conifers (pine / fir / needle)
  require(FoliageAuto::classify("", "NW_NATURE_TREE_NEEDLE_01.TGA") == C::Conifer, "needle -> Conifer");
  require(FoliageAuto::classify("", "NW_SEQ_NATURE_PINE_02.TGA") == C::Conifer, "pine -> Conifer");

  // Bushes, ferns, reeds, plants, herbs, grass spitzen
  require(FoliageAuto::classify("", "MOWOBUSH02.TGA") == C::Bush, "mowo bush -> Bush");
  require(FoliageAuto::classify("", "OW_NATURE_BUSH_03.TGA") == C::Bush, "ow bush -> Bush");
  require(FoliageAuto::classify("", "NW_NATURE_FARN_01.TGA") == C::Bush, "farn -> Bush");
  require(FoliageAuto::classify("", "MOWOFERN01.TGA") == C::Bush, "fern -> Bush");
  require(FoliageAuto::classify("", "MOWOREED01.TGA") == C::Bush, "reed -> Bush");
  require(FoliageAuto::classify("", "NW_NATURE_PLANT_02.TGA") == C::Bush, "plant -> Bush");
  require(FoliageAuto::classify("", "MODIHERB01.TGA") == C::Bush, "herb -> Bush");
  require(FoliageAuto::classify("", "NW_MISC_GRASS_SPITZEN_01.TGA") == C::Bush, "grass spitzen -> Bush");

  // Wall-hugging ivy (separate gentle class; actual stone moss wall excluded)
  require(FoliageAuto::classify("", "NW_CITY_IVY_FULL_01.TGA") == C::Ivy, "city ivy -> Ivy");
  require(FoliageAuto::classify("", "OWODWAEFEU.TGA") == C::Ivy, "efeu -> Ivy");
  require(FoliageAuto::classify("", "NW_MISC_MOSSWALL_RUIN_01.TGA") == C::None, "mosswall excluded");

  // Critical false-positive traps from base cache audit
  require(FoliageAuto::classify("", "OBJ_CITY_STREETLAMP_01.TGA") == C::None, "streetlamp excluded");
  require(FoliageAuto::classify("", "NW_NATURE_DARKWOOD_TREE_QUAD_01.TGA") == C::None, "darkwood tree quad ground excluded");
  require(FoliageAuto::classify("", "NW_NATURE_TREEBARK_01.TGA") == C::None, "treebark excluded");
  require(FoliageAuto::classify("", "NW_NATURE_WALDBODEN_03.TGA") == C::None, "waldboden ground excluded");
  require(FoliageAuto::classify("", "NW_NATURE_SWEETGRASS_01.TGA") == C::None, "sweetgrass ground excluded");
  require(FoliageAuto::classify("", "FIRE_COMPLETE_A0.TGA") == C::None, "fire excluded");
  require(FoliageAuto::classify("", "NW_CITY_PFLASTERSTEIN_01.TGA") == C::None, "pflasterstein excluded");
  require(FoliageAuto::classify("", "NW_MONASTERY_WALL_06.TGA") == C::None, "monastery wall excluded");
  require(FoliageAuto::classify("", "NW_MISC_DUCKWEED_01.TGA") == C::None, "duckweed excluded");
  require(FoliageAuto::classify("", "LEAF_A0.TGA") == C::None, "animated leaf sprite excluded");
  require(FoliageAuto::classify("", "OBJ_CITY_FLOWERPOT_01.TGA") == C::None, "flowerpot excluded");
  require(FoliageAuto::classify("", "NW_CITY_FLAG_01.TGA") == C::None, "flag cloth excluded");

  // Packing, reach & conservative travel bounds for AnchorAuto
  const auto pLeaf = FoliageAuto::autoParams("", "NW_NATURE_BRANCH_01.TGA");
  require(pLeaf.on && pLeaf.anchor == FoliageWind::AnchorAuto, "TreeLeaf packs with AnchorAuto");
  require(pLeaf.translucency > 0.4f && pLeaf.wind > 0.5f, "TreeLeaf has positive wind and translucency");
  const auto pIvy = FoliageAuto::autoParams("", "NW_CITY_IVY_FULL_01.TGA");
  require(pIvy.on && pIvy.wind < 0.4f, "Ivy keeps minimal lean so it stays attached to walls");
  const uint32_t bits = FoliageWind::pack(pLeaf, FoliageWind::Both);
  require(FoliageTree::isAuto(bits) && !FoliageTree::isTree(bits), "AnchorAuto does not trigger spruce AnchorTree path");
  const float reach = FoliageTree::reach(pLeaf, {-200.f, 0.f, -200.f}, {200.f, 500.f, 200.f});
  const float trv   = FoliageTree::travel(bits, reach);
  require(reach >= 499.f && trv > 10.f && trv < 40.f, "AnchorAuto reach & culling travel bounds sane");

  // Switch precedence
  FoliageAuto::setBenchSwitch(-1);
  FoliageAuto::setSwitch(true);
  require(FoliageAuto::enabled(), "foliageAuto default enabled");
  FoliageAuto::setSwitch(false);
  require(!FoliageAuto::enabled(), "foliageAuto ini off");
  FoliageAuto::setBenchSwitch(1);
  require(FoliageAuto::enabled(), "foliageAuto bench on overrides ini");
  FoliageAuto::setBenchSwitch(0);
  require(!FoliageAuto::enabled(), "foliageAuto bench off disables");
  FoliageAuto::setBenchSwitch(-1);
  FoliageAuto::setSwitch(true);
  }

void windowAutoAndFlameMath() {
  using S = WindowAuto::Style;

  // All 12 audited window archetypes
  require(WindowAuto::classify("", "NW_CITY_WINDOW_01.TGA") == S::ShutterStone, "city window 01 -> ShutterStone");
  require(WindowAuto::classify("", "NW_CITY_WINDOW_02.TGA") == S::ShutterFachwerk, "city window 02 -> ShutterFachwerk");
  require(WindowAuto::classify("", "NW_CITY_WINDOW_03.TGA") == S::ShutterFachwerk, "city window 03 -> ShutterFachwerk");
  require(WindowAuto::classify("", "NW_CITY_STONEWALL_WINDOW_01.TGA") == S::ShutterSingle, "stonewall -> ShutterSingle");
  require(WindowAuto::classify("", "NW_CITY_RICH_WINDOW_01.TGA") == S::LeadedRich, "rich -> LeadedRich");
  require(WindowAuto::classify("", "OBJ_CITY_WINDOWSTONE_01.TGA") == S::FullLeaded, "windowstone -> FullLeaded");
  require(WindowAuto::classify("", "NW_MONASTERY_WINDOW_09.TGA") == S::FullLeaded, "monastery 09 -> FullLeaded");
  require(WindowAuto::classify("", "NW_MONASTERY_WINDOW_01.TGA") == S::MonasteryLancet, "monastery 01 -> MonasteryLancet");
  require(WindowAuto::classify("", "NW_MONASTERY_WINDOW_10.TGA") == S::MonasteryLancet, "monastery 10 -> MonasteryLancet");
  require(WindowAuto::classify("", "NW_MONASTERY_WINDOW_06.TGA") == S::MonasteryRound, "monastery 06 -> MonasteryRound");
  require(WindowAuto::classify("", "NW_MONASTERY_WINDOW_11.TGA") == S::MonasteryRound, "monastery 11 -> MonasteryRound");
  require(WindowAuto::classify("", "NW_SHIP_WALLWINDOWS_01.TGA") == S::ShipCabins, "ship -> ShipCabins");
  require(WindowAuto::classify("", "NW_CITY_FACHWERKBASEMENT_WINDOW_01.TGA") == S::CellarSquare, "basement -> CellarSquare");
  require(WindowAuto::classify("", "NW_CITY_WINDOW_SMALL_01.TGA") == S::CellarDiamond, "small 01 -> CellarDiamond");
  require(WindowAuto::classify("", "NW_CITY_WINDOW_SMALL_02.TGA") == S::BoardedSlits, "small 02 -> BoardedSlits");
  require(WindowAuto::classify("", "OW_OLDCAMP_WINDOW_01.TGA") == S::OldCampOpening, "oldcamp 01 -> OldCampOpening");
  require(WindowAuto::classify("", "OCODWATORFENSTER.TGA") == S::OldCampOpening, "torfenster -> OldCampOpening");

  // Exclusions (open frames, curtains, interior walls, wind spells/mills)
  require(WindowAuto::classify("", "NW_MISC_WINDOW_01.TGA") == S::None, "misc open frame 01 excluded");
  require(WindowAuto::classify("", "NW_MISC_WINDOW_02.TGA") == S::None, "misc open frame 02 excluded");
  require(WindowAuto::classify("", "OBJ_CITY_WINDOWOODIN_01.TGA") == S::None, "curtain excluded");
  require(WindowAuto::classify("", "OCIDWASTONEINSIDEWINDOWS.TGA") == S::None, "inside windows excluded");
  require(WindowAuto::classify("", "OW_OLDCAMP_WINDOWINSIDE_01.TGA") == S::None, "oldcamp inside excluded");
  require(WindowAuto::classify("", "NW_MISC_WINDMILL_ROTOR_01.TGA") == S::None, "windmill excluded");
  require(WindowAuto::classify("", "DECAL_WINDFIST.TGA") == S::None, "windfist excluded");

  // Packing & switch precedence
  WindowGlow::Params wp;
  float em = 0.f;
  require(WindowAuto::autoParams("", "NW_SHIP_WALLWINDOWS_01.TGA", wp, em), "ship autoParams active");
  require(wp.on && wp.autoStyle == uint8_t(S::ShipCabins) && em > 0.8f, "ship params sane");
  const uint32_t bits = WindowGlow::pack(wp);
  require(WindowGlow::packedAutoStyle(bits) == uint8_t(S::ShipCabins), "packedAutoStyle round-trips");
  require(WindowGlow::packedUntil(bits) >= WindowGlow::Dawn - 0.1f, "ship cabins burn until dawn");

  WindowAuto::setBenchSwitch(-1);
  WindowAuto::setSwitch(true);
  require(WindowAuto::enabled(), "windowAuto default on");
  WindowAuto::setSwitch(false);
  require(!WindowAuto::enabled(), "windowAuto ini off");
  WindowAuto::setBenchSwitch(1);
  require(WindowAuto::enabled(), "windowAuto bench on overrides ini");
  WindowAuto::setBenchSwitch(0);
  require(!WindowAuto::enabled(), "windowAuto bench off disables");
  WindowAuto::setBenchSwitch(-1);
  WindowAuto::setSwitch(true);

  // VSM flame penumbra breathing (LightSource::currentSourceSize)
  LightSource staticLamp;
  staticLamp.setBaseSourceSize(10.f);
  staticLamp.setRange(400.f);
  staticLamp.setColor(Tempest::Vec3(1.f, 0.7f, 0.3f));
  staticLamp.update(1234);
  require(std::abs(staticLamp.currentSourceSize() - 10.f) < 1e-4f, "static lamp sourceSize unchanged");

  LightSource fireLamp;
  fireLamp.setBaseSourceSize(12.f);
  fireLamp.setColor(Tempest::Vec3(1.f, 0.55f, 0.15f));
  fireLamp.setRange({0.65f, 1.0f, 0.75f, 1.0f}, 500.f, 8.f, true);
  float minS = 1e9f, maxS = 0.f;
  for(uint64_t t = 0; t < 1000; t += 25) {
    fireLamp.update(t);
    const float sz = fireLamp.currentSourceSize();
    minS = std::min(minS, sz);
    maxS = std::max(maxS, sz);
    }
  require(maxS > minS + 0.5f, "dynamic fire lamp penumbra breathes with flame");
  require(minS >= 12.f * 0.71f && maxS <= 12.f * 1.39f, "dynamic fire penumbra stays in physical bounds");
  }

void hearthFireMath() {
  using F = HearthFire::FlameStyle;
  using E = HearthFire::EmberStyle;

  // Vanilla additive fire PFX & VisualDecal sprites classify cleanly
  require(HearthFire::classifyFlame("FIRE_HOT", "FIRE_COMPLETE_A0.TGA", true, false, false, false) == F::FlameTongue,
          "FIRE_HOT classifies as FlameTongue");
  require(HearthFire::classifyFlame("FIRE_COMPLETE_A0.TGA", "FIRE_COMPLETE_A0.TGA", true, false, false, false) == F::FlameTongue,
          "FIRE_COMPLETE decal classifies as FlameTongue");
  require(HearthFire::classifyFlame("TORCHFLAME.TGA", "TORCHFLAME.TGA", true, false, false, false) == F::FlameTongue,
          "TORCHFLAME classifies as FlameTongue");
  require(HearthFire::classifyFlame("FIRE_SMALL", "FLAME_A0.TGA", true, false, false, false) == F::FlameTongue,
          "FIRE_SMALL classifies as FlameTongue");
  require(HearthFire::classifyFlame("COALGLOW.TGA", "COALGLOW.TGA", true, false, false, false) == F::EmberGlow,
          "COALGLOW classifies as EmberGlow");
  require(HearthFire::classifyFlame("MFX_FIREBALL_INIT", "MFX_FIREBALL.TGA", true, false, false, false) == F::FireballSpell,
          "MFX_FIREBALL classifies as FireballSpell");
  require(HearthFire::classifyFlame("MFX_FIRERAIN_RAIN", "MFX_FIRERAIN_RAIN.TGA", true, false, false, false) == F::FireballSpell,
          "MFX_FIRERAIN classifies as FireballSpell");

  // Remastered multi-frame particles.d fire flipbooks upgrade cleanly via FlipbookFlame
  require(HearthFire::classifyFlame("OWN_CAMP_FLAME", "OWN_TORCH_FLAME.TGA", true, true, true, false) == F::FlipbookFlame,
          "OWN_CAMP_FLAME flipbook classifies as FlipbookFlame");
  require(HearthFire::classifyFlame("OWN_BRAZIER_LICKS", "OWN_TORCH_FLAME.TGA", true, true, true, false) == F::FlipbookFlame,
          "OWN_BRAZIER_LICKS flipbook classifies as FlipbookFlame");
  require(HearthFire::classifyFlame("OWN_LAMP_CANDLE", "OWN_CANDLE_FLAME.TGA", true, true, false, false) == F::FlipbookFlame,
          "OWN_LAMP_CANDLE flipbook classifies as FlipbookFlame");
  require(HearthFire::classifyFlame("OWN_LAMP_GLOW", "OWN_LAMP_GLOW.TGA", true, true, false, false) == F::None,
          "OWN_LAMP_GLOW excluded from FlipbookFlame");
  require(HearthFire::classifyFlame("OWN_SMOKE_WISPY", "OWN_SMOKE_WISPY.TGA", true, true, false, false) == F::None,
          "smoke flipbook excluded from FlipbookFlame");
  const uint32_t packed = HearthFire::packFlamePush(F::FlipbookFlame, 8, 4);
  require((packed & 0xFFu) == uint32_t(F::FlipbookFlame) &&
          ((packed >> 8u) & 0xFFu) == 8u && ((packed >> 16u) & 0xFFu) == 4u,
          "packFlamePush packs style and atlas grid");

  // Priority & exclusions: non-flipbook explicit hdr, haze, non-additive, smoke, magic, lights
  require(HearthFire::classifyFlame("OWN_TORCH_FLAME", "FIRE_COMPLETE_A0.TGA", true, false, true, false) == F::None,
          "non-flipbook explicit particles.d hdr keeps priority");
  require(HearthFire::classifyFlame("FIRE_HOT", "FIRE_COMPLETE_A0.TGA", false, false, false, false) == F::None,
          "non-additive sprite skipped");
  require(HearthFire::classifyFlame("FIRE_HOT", "FIRE_COMPLETE_A0.TGA", true, false, false, true) == F::None,
          "heat haze sprite skipped");
  require(HearthFire::classifyFlame("FIRE_SMOKE", "FIRESMOKE.TGA", true, false, false, false) == F::None,
          "smoke excluded");
  require(HearthFire::classifyFlame("FIRE_SPARKS", "SPARK.TGA", true, false, false, false) == F::None,
          "sparks excluded");
  require(HearthFire::classifyFlame("MFX_LIGHTNING_FLASH", "FLASH_A0.TGA", true, false, false, false) == F::None,
          "lightning flash excluded");
  require(HearthFire::classifyFlame("LIGHT_GLOW", "SIMPLEGLOW.TGA", true, false, false, false) == F::None,
          "generic light glow excluded");

  // Hearth, brazier, stove, and lava solid ember beds
  require(HearthFire::classifyEmber("MOSTFIREPLACE02", "MOSTFIREPLACE02.TGA") == E::FireplaceCoal,
          "MOSTFIREPLACE02 classifies as FireplaceCoal");
  require(HearthFire::classifyEmber("", "MOWOFIREPLACE01.TGA") == E::FireplaceCoal,
          "MOWOFIREPLACE01 classifies as FireplaceCoal");
  require(HearthFire::classifyEmber("", "MOMEBRAZIER.TGA") == E::BrazierCoal,
          "MOMEBRAZIER classifies as BrazierCoal");
  require(HearthFire::classifyEmber("", "OBJ_CITY_STOVE_01.TGA") == E::StoveGrate,
          "OBJ_CITY_STOVE_01 classifies as StoveGrate");
  require(HearthFire::classifyEmber("", "OBJ_CITY_STOVE_02.TGA") == E::StoveDoor,
          "OBJ_CITY_STOVE_02 classifies as StoveDoor");
  require(HearthFire::classifyEmber("", "TPL_LAVA_A0.TGA") == E::LavaFlow,
          "TPL_LAVA classifies as LavaFlow");

  // Visually audited non-ember exclusions
  require(HearthFire::classifyEmber("", "MOMESMELT01.TGA") == E::None, "MOMESMELT01 excluded");
  require(HearthFire::classifyEmber("", "NW_MISC_OILLAMP_01.TGA") == E::None, "oillamp wood excluded");
  require(HearthFire::classifyEmber("", "OBJ_CITY_STREETLAMP_01.TGA") == E::None, "streetlamp post excluded");
  require(HearthFire::classifyEmber("", "OW_MISC_BURNED_WOOD_01.TGA") == E::None, "cold burned wood excluded");
  require(HearthFire::classifyEmber("", "OW_FIREDRAGON_VOLCANO_01.TGA") == E::None, "volcano rock excluded");

  uint8_t st = 0;
  float em = 0.f;
  require(HearthFire::autoEmberParams("", "MOSTFIREPLACE02.TGA", st, em, false), "fireplace autoEmberParams static");
  require(st == uint8_t(E::FireplaceCoal) && em > 0.7f, "fireplace style and emissive valid");
  st = 0; em = 0.f;
  require(!HearthFire::autoEmberParams("", "TPL_LAVA_A0.TGA", st, em, false), "lava skipped in non-animated pass");
  require(HearthFire::autoEmberParams("", "TPL_LAVA_A0.TGA", st, em, true), "lava enabled in animated pass");
  require(st == uint8_t(E::LavaFlow) && em > 0.9f, "lava style and emissive valid");

  // Switch precedence
  HearthFire::setBenchSwitch(-1);
  HearthFire::setSwitch(true);
  require(HearthFire::enabled(), "hearthFire default on");
  HearthFire::setSwitch(false);
  require(!HearthFire::enabled(), "hearthFire ini off");
  HearthFire::setBenchSwitch(1);
  require(HearthFire::enabled(), "hearthFire bench on overrides ini");
  HearthFire::setBenchSwitch(0);
  require(!HearthFire::enabled(), "hearthFire bench off disables");
  HearthFire::setBenchSwitch(-1);
  HearthFire::setSwitch(true);
  }

void riverFlowMath() {
  using namespace RiverFlow;
  // 1. Switches, struct layouts & CFL stability bound.
  static_assert(sizeof(ActorGpu) == 32u, "ActorGpu std430 stride");
  static_assert(sizeof(SimPush)  == 64u, "SimPush push-constant stride");
  bool sw = false;
  require(parseSwitch("on", sw) && sw, "river parseSwitch on");
  require(parseSwitch("0", sw) && !sw, "river parseSwitch 0");
  require(!parseSwitch("maybe", sw), "river parseSwitch rejects invalid");
  require(resolveEnabled(true, 0) == false, "river bench 0 overrides ini");
  require(resolveEnabled(false, 1) == true, "river bench 1 overrides ini");
  const float cfl = cflNumber(SimWaveSpeedCms, SimMaxSubstepSec, SimCellSizeCm);
  require(cfl > 0.01f && cfl < 0.5f, "LOD0 2.5D wave solver satisfies strict CFL < 0.5");

  // 2. Material classifiers (ocean vs mountain river).
  require(isOceanWater("NW_WATER_LAKE01__OCEAN_CLOSE_01", "NW_WATER_LAKE01_A0.TGA", 1u),
          "Khorinis ocean classified as calm ocean");
  require(!isOceanWater("NW_MISC_SWAMPWATER_01_SEA_01", "NW_MISC_SWAMPWATER_01.TGA", 0u),
          "mountain river NW_MISC_SWAMPWATER_01_SEA_01 is NOT ocean");

  // 3. Exact zero encoding (128 == 0.0 m/s) & symmetric velocity round-trip.
  require(encodeVel(0.f) == 128u, "zero flow encodes to exact 128");
  require(std::abs(decodeVel(128u)) < 1e-6f, "128 decodes to exact 0.0 m/s");
  require(std::abs(decodeVel(encodeVel(3.2f)) - 3.2f) < 0.06f, "+3.2 m/s round-trip within 6 cm/s");
  require(std::abs(decodeVel(encodeVel(-2.7f)) + 2.7f) < 0.06f, "-2.7 m/s round-trip within 6 cm/s");

  // 4. World-snapped origin alignment for LOD 1 (75 cm) and LOD 0 (12.5 cm).
  float fx0 = 0.f, fz0 = 0.f, sx0 = 0.f, sz0 = 0.f, sx1 = 0.f, sz1 = 0.f;
  snapFlowOrigin(1234.f, -5678.f, fx0, fz0);
  require(std::abs(std::fmod(fx0, FlowCellSizeCm)) < 1e-3f && std::abs(std::fmod(fz0, FlowCellSizeCm)) < 1e-3f,
          "LOD1 origin snaps to 75 cm texels");
  snapSimOrigin(100.f, 200.f, sx0, sz0);
  snapSimOrigin(112.5f, 200.f, sx1, sz1);
  require(std::abs((sx1 - sx0) - SimCellSizeCm) < 1e-3f && std::abs(sz1 - sz0) < 1e-3f,
          "LOD0 origin advances by exactly one 12.5 cm texel (zero swimming)");

  // 5. Downhill velocity extraction from sloped river triangle vs calm ocean.
  const Tri sloped = makeWaterTri({0.f, 400.f, 0.f}, {400.f, 200.f, 0.f}, {0.f, 400.f, 400.f},
                                  {0.f, 0.f}, {1.f, 0.f}, {0.f, 1.f}, {0.f, 0.f}, false, false);
  require(sloped.flowVx > 1.2f && std::abs(sloped.flowVz) < 0.05f && sloped.rapids > 0.5f,
          "triangle sloping down +X produces strong +X downhill flow and rapids");
  const Tri ocean = makeWaterTri({0.f, 400.f, 0.f}, {400.f, 200.f, 0.f}, {0.f, 400.f, 400.f},
                                 {0.f, 0.f}, {1.f, 0.f}, {0.f, 1.f}, {0.f, 0.f}, true, false);
  require(ocean.flowVx == 0.f && ocean.flowVz == 0.f && ocean.rapids == 0.f,
          "ocean triangle keeps zero river current");

  // 6. Flow rasterization, obstacle boulder deflection & bridge actor height filtering.
  std::vector<Tri> waterTris;
  // Wide river channel sloping down +X from x=0..4000, z=-1000..1000.
  waterTris.push_back(makeWaterTri({0.f, 600.f, -1000.f}, {4000.f, 0.f, -1000.f}, {4000.f, 0.f, 1000.f},
                                   {0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 0.f}, false, false));
  waterTris.push_back(makeWaterTri({0.f, 600.f, -1000.f}, {4000.f, 0.f, 1000.f}, {0.f, 600.f, 1000.f},
                                   {0.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}, {0.f, 0.f}, false, false));
  // Protruding rock boulder right in the middle of the river at x=1800..2200, z=-200..200 (y=420 > waterY~300).
  std::vector<ObstacleTri> obsTris;
  auto addObs = [&](Tempest::Vec3 a, Tempest::Vec3 b, Tempest::Vec3 c) {
    ObstacleTri o;
    o.x[0]=a.x; o.y[0]=a.y; o.z[0]=a.z;
    o.x[1]=b.x; o.y[1]=b.y; o.z[1]=b.z;
    o.x[2]=c.x; o.y[2]=c.y; o.z[2]=c.z;
    o.minX=std::min({a.x,b.x,c.x}); o.maxX=std::max({a.x,b.x,c.x});
    o.minY=std::min({a.y,b.y,c.y}); o.maxY=std::max({a.y,b.y,c.y});
    o.minZ=std::min({a.z,b.z,c.z}); o.maxZ=std::max({a.z,b.z,c.z});
    obsTris.push_back(o);
    };
  addObs({1800.f, 420.f, -200.f}, {2200.f, 420.f, -200.f}, {2200.f, 420.f, 200.f});
  addObs({1800.f, 420.f, -200.f}, {2200.f, 420.f,  200.f}, {1800.f, 420.f, 200.f});

  std::vector<uint8_t> rgba;
  std::vector<float>   waterY;
  // FlowCellSizeCm = 75 cm -> cell (64,64) center = origin + 64.5*75 = origin + 4837.5 -> world (2037.5, 37.5) inside boulder.
  const float ox = -2800.f, oz = -4800.f;
  const bool any = rasterizeFlowField(waterTris, obsTris, ox, oz, rgba, waterY);
  require(any, "rasterizeFlowField detects sloped river");
  const size_t rockCell = size_t(64) * size_t(FlowGridSize) + size_t(64);
  require(rgba[rockCell * 4u + 3u] == 0u, "protruding boulder zeroes openWater mask");
  const size_t openCell = size_t(71) * size_t(FlowGridSize) + size_t(54); // x~1287, z~562 (open river)
  require(rgba[openCell * 4u + 3u] > 180u && decodeVel(rgba[openCell * 4u + 0u]) > 0.5f,
          "open river cell preserves strong +X downhill flow");
  require(waterY[openCell] > 200.f && waterY[openCell] < 550.f, "waterY matches interpolated river elevation");

  // 7. Narrow sloped gully with steep overhanging bank does NOT self-block creek flow.
  std::vector<Tri> narrowTris;
  narrowTris.push_back(makeWaterTri({0.f, 400.f, -60.f}, {800.f, 320.f, -60.f}, {800.f, 320.f, 60.f},
                                    {0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 0.f}, false, false));
  narrowTris.push_back(makeWaterTri({0.f, 400.f, -60.f}, {800.f, 320.f, 60.f}, {0.f, 400.f, 60.f},
                                    {0.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}, {0.f, 0.f}, false, false));
  std::vector<ObstacleTri> bankObs;
  auto addBank = [&](Tempest::Vec3 a, Tempest::Vec3 b, Tempest::Vec3 c) {
    ObstacleTri o;
    o.x[0]=a.x; o.y[0]=a.y; o.z[0]=a.z;
    o.x[1]=b.x; o.y[1]=b.y; o.z[1]=b.z;
    o.x[2]=c.x; o.y[2]=c.y; o.z[2]=c.z;
    o.minX=std::min({a.x,b.x,c.x}); o.maxX=std::max({a.x,b.x,c.x});
    o.minY=std::min({a.y,b.y,c.y}); o.maxY=std::max({a.y,b.y,c.y});
    o.minZ=std::min({a.z,b.z,c.z}); o.maxZ=std::max({a.z,b.z,c.z});
    bankObs.push_back(o);
    };
  addBank({0.f, 480.f, -90.f}, {800.f, 400.f, -90.f}, {800.f, 400.f, 90.f});
  addBank({0.f, 480.f, -90.f}, {800.f, 400.f,  90.f}, {0.f, 480.f, 90.f});
  std::vector<uint8_t> narrowRgba;
  std::vector<float>   narrowY;
  require(rasterizeFlowField(narrowTris, bankObs, -4400.f, -4800.f, narrowRgba, narrowY),
          "narrow sloped creek rasterizes");
  const size_t creekCell = size_t(64) * size_t(FlowGridSize) + size_t(64);
  require(narrowRgba[creekCell * 4u + 3u] >= 45u && decodeVel(narrowRgba[creekCell * 4u + 0u]) > 0.5f,
          "narrow sloped creek bordering dry banks preserves downhill flow instead of self-blocking");

  // 8. Bridge vs wading height filter.
  const float wy = waterY[openCell];
  require(isActorInWaterBand(wy - 80.f, wy), "wading actor (waist-deep) injects wakes");
  require(isActorInWaterBand(wy + 15.f, wy), "stepping actor (ankle-deep) injects wakes");
  require(!isActorInWaterBand(wy + 220.f, wy), "actor on bridge above river does NOT inject wakes");
  require(!isActorInWaterBand(100.f, EmptyWaterY), "actor on dry land does NOT inject wakes");
  }

void renderGraphMath() {
  using namespace RenderGraph;

  // 1. Format byte sizes and AttachmentDesc estimatedBytes().
  require(bytesPerPixel(TextureFormat::R8) == 1u, "R8 is 1 bpp");
  require(bytesPerPixel(TextureFormat::RG8) == 2u, "RG8 is 2 bpp");
  require(bytesPerPixel(TextureFormat::R16) == 2u, "R16 is 2 bpp");
  require(bytesPerPixel(TextureFormat::R11G11B10UF) == 4u, "R11G11B10UF is 4 bpp");
  require(bytesPerPixel(TextureFormat::RG16F) == 4u, "RG16F is 4 bpp");
  require(bytesPerPixel(TextureFormat::RGBA8) == 4u, "RGBA8 is 4 bpp");
  require(bytesPerPixel(TextureFormat::RGBA16F) == 8u, "RGBA16F is 8 bpp");
  require(bytesPerPixel(TextureFormat::RGBA32F) == 16u, "RGBA32F is 16 bpp");

  const RenderGraph::AttachmentDesc fullRgba16f{TextureFormat::RGBA16F, 1920u, 1080u};
  const RenderGraph::AttachmentDesc fullR11{TextureFormat::R11G11B10UF, 1920u, 1080u};
  const RenderGraph::AttachmentDesc halfRgba16f{TextureFormat::RGBA16F, 960u, 540u};
  require(fullRgba16f.estimatedBytes() == 1920ull * 1080ull * 8ull, "1080p RGBA16F byte estimate");

  // 2. Same-frame aliasing, overlapping lifetime isolation, and format separation.
  PoolModel pool;
  pool.beginFrame();
  bool needsAlloc = false;
  const uint32_t sSurfRaw = pool.acquire(fullRgba16f, "surfaceRefl.raw", needsAlloc);
  require(needsAlloc, "first acquire allocates GPU slot");
  pool.release(sSurfRaw);

  const uint32_t sWaterRaw = pool.acquire(fullRgba16f, "waterRefl.raw", needsAlloc);
  require(!needsAlloc && sWaterRaw == sSurfRaw, "waterRefl.raw aliases surfaceRefl.raw in same frame");
  pool.release(sWaterRaw);

  // Format separation: R11G11B10UF must NOT reuse RGBA16F slot, but second R11G11B10UF aliases first.
  const uint32_t sSss = pool.acquire(fullR11, "sss.temp", needsAlloc);
  require(needsAlloc && sSss != sSurfRaw, "distinct format allocates distinct slot");
  pool.release(sSss);
  const uint32_t sHaze = pool.acquire(fullR11, "sceneHaze", needsAlloc);
  require(!needsAlloc && sHaze == sSss, "sceneHaze aliases sss.temp in same frame");
  pool.release(sHaze);

  // AsyncComputeSharingScope RAII nesting & AttachmentDesc asyncComputeShared slot isolation.
  require(!Device::AsyncComputeSharingScope::current(), "default image sharing must be EXCLUSIVE");
  {
    Device::AsyncComputeSharingScope outer(true);
    require(Device::AsyncComputeSharingScope::current(), "outer scope enables CONCURRENT");
    {
      Device::AsyncComputeSharingScope inner(false);
      require(!Device::AsyncComputeSharingScope::current(), "nested scope overrides to EXCLUSIVE");
    }
    require(Device::AsyncComputeSharingScope::current(), "outer scope restored after inner exit");
  }
  require(!Device::AsyncComputeSharingScope::current(), "default EXCLUSIVE restored after outer exit");
  const RenderGraph::AttachmentDesc fullRgba8Excl  {TextureFormat::RGBA8, 1920u, 1080u, false};
  const RenderGraph::AttachmentDesc fullRgba8Shared{TextureFormat::RGBA8, 1920u, 1080u, true};
  PoolModel sharePool;
  sharePool.beginFrame();
  const uint32_t sExcl   = sharePool.acquire(fullRgba8Excl,   "decals.dbufColor", needsAlloc);
  require(needsAlloc, "exclusive RGBA8 allocates own slot");
  sharePool.release(sExcl);
  const uint32_t sShared = sharePool.acquire(fullRgba8Shared, "decals.outDiff",   needsAlloc);
  require(needsAlloc && sShared != sExcl, "asyncComputeShared slot must not alias EXCLUSIVE slot");
  sharePool.release(sShared);

  // Overlapping lifetimes (like DoF farRaw + nearRaw -> release -> farFill + nearFill).
  const uint32_t sFarRaw = pool.acquire(halfRgba16f, "dof.farRaw", needsAlloc);
  require(needsAlloc, "half-res slot 1 allocated");
  const uint32_t sNearRaw = pool.acquire(halfRgba16f, "dof.nearRaw", needsAlloc);
  require(needsAlloc && sNearRaw != sFarRaw, "overlapping lifetime allocates distinct slot");
  require(pool.activeCount() == 2u, "two slots active simultaneously");
  pool.release(sFarRaw);
  pool.release(sNearRaw);

  const uint32_t sFarFill = pool.acquire(halfRgba16f, "dof.farFill", needsAlloc);
  require(!needsAlloc && (sFarFill == sFarRaw || sFarFill == sNearRaw), "farFill aliases freed half-res slot");
  const uint32_t sNearFill = pool.acquire(halfRgba16f, "dof.nearFill", needsAlloc);
  require(!needsAlloc && sNearFill != sFarFill, "nearFill aliases second freed half-res slot");
  pool.release(sFarFill);
  pool.release(sNearFill);

  const PoolStats st1 = pool.stats();
  require(st1.activeCount == 0u, "all slots released at frame end");
  require(st1.slotCount == 4u, "8 transient requests fit into 4 pooled slots");
  require(st1.acquireCount == 8u, "8 total acquires recorded");
  require(st1.sameFrameReuse == 4u, "4 same-frame alias reuses recorded");
  require(st1.savedBytes == fullRgba16f.estimatedBytes() + fullR11.estimatedBytes() + 2ull * halfRgba16f.estimatedBytes(),
          "savedBytes equals sum of same-frame aliased allocations");
  require(st1.poolBytes < st1.requestedBytes, "pool VRAM strictly smaller than unaliased transient sum");

  // 3. Steady-state Frame 2: zero GPU allocations.
  pool.beginFrame();
  const uint32_t f2a = pool.acquire(fullRgba16f, "surfaceRefl.raw", needsAlloc);
  require(!needsAlloc, "steady-state frame reuses across frames without alloc");
  pool.release(f2a);
  const uint32_t f2b = pool.acquire(fullRgba16f, "waterRefl.raw", needsAlloc);
  require(!needsAlloc && f2b == f2a, "steady-state same-frame aliasing persists");
  pool.release(f2b);
  require(pool.stats().reuseCount == 2u && pool.stats().sameFrameReuse == 1u,
          "cross-frame reuse vs same-frame alias counts match");

  // 4. Idle eviction after IdleEvictFrames frees unused slots and recycles metadata indices.
  std::vector<uint32_t> evicted;
  for(uint32_t f = 0; f < PoolModel::IdleEvictFrames; ++f) {
    pool.beginFrame();
    const uint32_t keep = pool.acquire(fullRgba16f, "keepAlive", needsAlloc);
    require(!needsAlloc, "kept slot stays allocated");
    pool.release(keep);
    pool.collectEvictions(PoolModel::IdleEvictFrames, evicted);
    }
  const PoolStats stEvict = pool.stats();
  require(stEvict.slotCount == 1u, "only kept slot survives after IdleEvictFrames");
  require(stEvict.evictedCount == 3u, "3 idle slots evicted");
  const size_t metaCapBefore = pool.slots().size();
  pool.beginFrame();
  const uint32_t sReusedIdx = pool.acquire(RenderGraph::AttachmentDesc{TextureFormat::RG16F, 640u, 360u}, "mb.vel", needsAlloc);
  require(needsAlloc && pool.slots().size() == metaCapBefore, "new allocation reuses evicted metadata index");
  pool.release(sReusedIdx);

  // 5. Reset clears all pooled slots cleanly.
  pool.reset();
  require(pool.stats().slotCount == 0u && pool.stats().poolBytes == 0u, "reset empties pool");

  // 6. FrameGraph pass ledger & missing dependency verification.
  FrameGraph fg;
  fg.beginFrame(ResNone);
  fg.recordPass("SkyPrepare", ResNone, ResSky);
  fg.recordPass("HiZ", ResNone, ResHiZ | ResDepth);
  fg.recordPass("GBuffer", ResHiZ | ResDepth, ResGBuffer | ResDepth);
  fg.recordPass("DirectAndAmbient", ResGBuffer | ResDepth | ResSky, ResSceneLinear);
  fg.recordPass("Tonemapping", ResSceneLinear, ResFinal);
  require(fg.passCount() == 5u, "FrameGraph records 5 passes");
  require(fg.missingDependencyCount() == 0u, "valid pass order has zero missing dependencies");
  require((fg.writtenMask() & ResFinal) != 0u, "final resource marked written");

  fg.beginFrame(ResNone);
  fg.recordPass("Fog", ResSceneLinear | ResDepth, ResFog);
  require(fg.missingDependencyCount() == 1u, "unproduced read increments missingDependencyCount");

  // 7. Physical heap aliasing (PoolModel::acquireAliased): cross-format/cross-size packing, alignment & barriers.
  {
    PoolModel ap;
    ap.beginFrame();
    bool alloc = false, barrier = false;
    const RenderGraph::AttachmentDesc fullRgba8{TextureFormat::RGBA8, 2560u, 1440u};
    const RenderGraph::AttachmentDesc fullR32u {TextureFormat::R32U,  2560u, 1440u};
    const uint64_t align64k = 65536u;
    const uint64_t szRgba8  = fullRgba8.estimatedBytes();   // 14.7 MiB
    const uint64_t szRgba16 = fullRgba16f.estimatedBytes(); // 29.5 MiB
    const uint64_t szHalf16 = halfRgba16f.estimatedBytes(); // 7.37 MiB

    // WetSurfaces holds 3 full-res targets concurrently.
    const uint32_t w0 = ap.acquireAliased(fullRgba8, szRgba8, align64k, "wet.diffuse", alloc, barrier);
    const uint32_t w1 = ap.acquireAliased(fullR32u,  szRgba8, align64k, "wet.normal",  alloc, barrier);
    const uint32_t w2 = ap.acquireAliased(fullRgba8, szRgba8, align64k, "wet.orm",     alloc, barrier);
    require(alloc && !barrier, "initial wet allocations need no alias barrier");
    require(ap.slots()[w0].heapOffset == 0u, "first aliased slot placed at offset 0");
    require((ap.slots()[w1].heapOffset % align64k) == 0u && ap.slots()[w1].heapOffset >= szRgba8,
            "second live slot respects alignment and does not overlap first");
    require((ap.slots()[w2].heapOffset % align64k) == 0u && ap.slots()[w2].heapOffset >= ap.slots()[w1].heapOffset + szRgba8,
            "third live slot does not overlap second");
    ap.release(w0);
    ap.release(w1);
    ap.release(w2);

    // MotionBlur requests a COMPLETELY DIFFERENT format (RGBA16F full-res) after WetSurfaces released:
    // must physically alias starting at offset 0 and request an alias barrier!
    const uint32_t mbOut = ap.acquireAliased(fullRgba16f, szRgba16, align64k, "motionBlur.output", alloc, barrier);
    require(alloc && barrier, "cross-format reuse of freed physical heap range emits alias barrier");
    require(ap.slots()[mbOut].heapOffset == 0u, "RGBA16F motionBlur.output physically aliases offset 0 freed by wet.*");
    const uint32_t dofHalf = ap.acquireAliased(halfRgba16f, szHalf16, align64k, "dof.halfColor", alloc, barrier);
    require(ap.slots()[dofHalf].heapOffset >= szRgba16 && (ap.slots()[dofHalf].heapOffset % align64k) == 0u,
            "concurrent half-res slot packs right after live motionBlur.output");
    ap.release(dofHalf);
    ap.release(mbOut);

    const PoolStats ast = ap.stats();
    require(ast.activeCount == 0u, "aliased pool has zero active slots at frame end");
    require(ast.physicalAliasReuses >= 2u, "cross-format physical heap overlaps counted");
    require(ast.aliasBarriers >= 2u, "alias barriers recorded for overlapping physical reuse");
    require(ast.heapHighWater < ast.requestedBytes, "physical heap high-water strictly smaller than requested sum");

    // Steady-state Frame 2: zero GPU re-allocations, first acquire signals cross-frame alias barrier.
    ap.beginFrame();
    const uint32_t w0f2 = ap.acquireAliased(fullRgba8, szRgba8, align64k, "wet.diffuse", alloc, barrier);
    require(!alloc && w0f2 == w0 && barrier, "Frame 2 reuses slot without alloc and emits cross-frame alias barrier");
    ap.release(w0f2);

    // Heap generation growth retires old generation slots cleanly without leaking active slots.
    ap.beginFrame();
    const uint32_t liveOld = ap.acquireAliased(fullRgba8, szRgba8, align64k, "old.live", alloc, barrier);
    ap.advanceHeapGeneration(128ull * 1024ull * 1024ull);
    const uint32_t liveNew = ap.acquireAliased(fullRgba16f, szRgba16, align64k, "new.live", alloc, barrier);
    require(alloc && ap.slots()[liveNew].heapOffset == 0u && ap.slots()[liveNew].heapGeneration == 1u,
            "new generation places cleanly at offset 0");
    ap.release(liveOld);
    ap.release(liveNew);
    std::vector<uint32_t> oldSlots;
    ap.collectOldGenerationSlots(oldSlots);
    require(!oldSlots.empty(), "old generation slots collected for recycling");
  }

  // 8. Compiling FrameGraph DAG: dead-pass culling, lifetimes, coalesced barriers & AsyncCompute cross-queue syncs.
  {
    FrameGraph cfg;
    cfg.beginFrame(ResNone);
    cfg.recordPass("SkyPrepare",       ResNone,                     ResSky,                        QueueKind::Graphics);
    cfg.recordPass("GBuffer",          ResNone,                     ResGBuffer | ResDepth,         QueueKind::Graphics);
    cfg.recordPass("SSAO",             ResGBuffer | ResDepth,       ResSSAO,                       QueueKind::AsyncCompute);
    cfg.recordPass("DeadDebugPass",    ResGBuffer,                  ResFog,                        QueueKind::Graphics);
    cfg.recordPass("DirectAndAmbient", ResGBuffer | ResDepth | ResSSAO | ResSky, ResSceneLinear,   QueueKind::Graphics);
    cfg.recordPass("Tonemapping",      ResSceneLinear,              ResFinal,                      QueueKind::Graphics);

    const auto plan = cfg.compile(ResFinal);
    require(plan.livePasses.size() == 5u, "5 passes reachable from ResFinal");
    require(plan.culledPasses.size() == 1u && plan.culledPasses[0] == 3u, "unreachable DeadDebugPass culled");
    require(plan.asyncComputePasses == 1u, "1 live AsyncCompute pass identified");
    require(plan.crossQueueSyncs == 2u, "2 cross-queue syncs (GBuffer->SSAO and SSAO->DirectAndAmbient)");
    require(!plan.lifetimes.empty() && !plan.barriers.empty(), "lifetimes and coalesced barriers populated");
    // Verify GBuffer -> SSAO coalesces ResGBuffer | ResDepth into a SINGLE barrier edge.
    uint32_t gbufToSsaoEdges = 0;
    for(const auto& e : plan.barriers) {
      if(e.srcPass == 1u && e.dstPass == 2u) {
        ++gbufToSsaoEdges;
        require(e.resourceMask == (ResGBuffer | ResDepth) && e.crossQueue,
                "GBuffer->SSAO edge coalesces ResGBuffer|ResDepth and marks crossQueue");
        }
      }
    require(gbufToSsaoEdges == 1u, "exactly one coalesced barrier edge between GBuffer and SSAO");
  }

  // 9. Overwritten producer culling vs read-modify-write retention in FrameGraph::compile().
  {
    FrameGraph ow;
    ow.beginFrame(ResNone);
    ow.recordPass("OldProducer", ResNone,        ResSceneLinear, QueueKind::Graphics); // overwritten -> dead
    ow.recordPass("Overwrite",   ResNone,        ResSceneLinear, QueueKind::Graphics); // satisfies ResSceneLinear
    ow.recordPass("BlendRMW",    ResSceneLinear, ResSceneLinear, QueueKind::Graphics); // read-modify-write -> keeps Overwrite
    ow.recordPass("Tonemapping", ResSceneLinear, ResFinal,       QueueKind::Graphics);

    const auto plan = ow.compile(ResFinal);
    require(plan.livePasses.size() == 3u, "Overwrite, BlendRMW and Tonemapping stay live");
    require(plan.culledPasses.size() == 1u && plan.culledPasses[0] == 0u,
            "overwritten OldProducer is culled once Overwrite satisfies ResSceneLinear");
  }

  // 10. Write-after-Read (WaR) dependencies across queues in FrameGraph::compile().
  {
    FrameGraph war;
    war.beginFrame(ResNone);
    war.recordPass("DepthPrepass",   ResNone,              ResDepth,       QueueKind::Graphics);
    war.recordPass("AsyncSSAO",      ResDepth,             ResSSAO,        QueueKind::AsyncCompute);
    war.recordPass("DepthOverwrite", ResDepth,             ResDepth,       QueueKind::Graphics);
    war.recordPass("Final",          ResDepth | ResSSAO,   ResFinal,       QueueKind::Graphics);

    const auto plan = war.compile(ResFinal);
    require(plan.livePasses.size() == 4u && plan.culledPasses.empty(), "all 4 passes live");
    bool sawWarEdge = false;
    for(const auto& e : plan.barriers) {
      if(e.srcPass == 1u && e.dstPass == 2u) {
        sawWarEdge = true;
        require(e.resourceMask == ResDepth && e.crossQueue,
                "AsyncSSAO -> DepthOverwrite WaR edge on ResDepth marked crossQueue");
        }
      }
    require(sawWarEdge, "WaR barrier emitted from async depth reader to subsequent depth writer");
    // Cross-queue edges: DepthPrepass->AsyncSSAO (RaW), AsyncSSAO->DepthOverwrite (WaR), AsyncSSAO->Final (RaW).
    require(plan.crossQueueSyncs == 3u, "all 3 cross-queue syncs counted including WaR");
  }

  // 11. 64-bit NonUniqResId bit-width & Stage 1B AsyncCompute (SSAO+GI overlapping Shadows+FogAndClouds) DAG.
  {
    require(sizeof(Tempest::NonUniqResId) == 8u, "NonUniqResId widened to 64 bits to halve false-positive barrier collisions");
    const auto bit40 = Tempest::NonUniqResId(uint64_t(1) << 40);
    const auto bit63 = Tempest::NonUniqResId(uint64_t(1) << 63);
    require(((bit40 | bit63) & bit63) == bit63 && ((bit40 & bit63) == Tempest::NonUniqResId::I_None),
            "64-bit NonUniqResId bitwise ops preserve upper 32 bits");
    require((Tempest::NonUniqResId::I_All & bit63) == bit63, "I_All covers bit 63");

    FrameGraph ac;
    ac.beginFrame(ResNone);
    ac.recordPass("SkyPrepare",       ResNone,                     ResSky,                 QueueKind::Graphics);
    ac.recordPass("GBuffer",          ResNone,                     ResGBuffer | ResDepth,  QueueKind::Graphics);
    ac.recordPass("SSAO",             ResDepth | ResGBuffer,       ResSSAO,                QueueKind::AsyncCompute);
    ac.recordPass("GI",               ResDepth | ResGBuffer | ResSky, ResGI,               QueueKind::AsyncCompute);
    ac.recordPass("Shadows",          ResDepth | ResGBuffer,       ResShadows,             QueueKind::Graphics);
    ac.recordPass("FogAndClouds",     ResGBuffer | ResSky | ResDepth | ResShadows, ResClouds, QueueKind::Graphics);
    ac.recordPass("DirectAndAmbient", ResGBuffer | ResDepth | ResSSAO | ResShadows | ResSky | ResClouds | ResGI, ResSceneLinear, QueueKind::Graphics);
    ac.recordPass("Tonemapping",      ResSceneLinear,              ResFinal,               QueueKind::Graphics);
    const auto plan = ac.compile(ResFinal);
    require(plan.livePasses.size() == 8u && plan.culledPasses.empty(), "all 8 Stage 1B passes live");
    require(plan.asyncComputePasses == 2u, "SSAO and GI scheduled on AsyncCompute queue");
    // Cross-queue edges: GBuffer->SSAO, SkyPrepare->GI, GBuffer->GI, SSAO->DirectAndAmbient, GI->DirectAndAmbient = 5.
    require(plan.crossQueueSyncs == 5u, "exact cross-queue syncs for SSAO+GI overlapping Shadows+FogAndClouds");
  }

  // 12. Stage 4: WorldDecals (7 targets) + WetSurfaces (3 targets) + RGBA16F Bloom (6 mips) heap aliasing & TemporalUpscaleDesc.
  {
    PoolModel s4;
    s4.beginFrame();
    bool alloc = false, barrier = false;
    const uint64_t align64k = 65536u;
    const RenderGraph::AttachmentDesc decRgba8{TextureFormat::RGBA8, 2560u, 1440u};
    const RenderGraph::AttachmentDesc decR32u {TextureFormat::R32U,  2560u, 1440u};
    const uint64_t sz4 = decRgba8.estimatedBytes();

    // WorldDecals acquires 4 DBuffer + 3 output targets, then releases the 4 DBuffer targets on return.
    const uint32_t db0 = s4.acquireAliased(decRgba8, sz4, align64k, "decals.dbufColor",  alloc, barrier);
    const uint32_t db1 = s4.acquireAliased(decRgba8, sz4, align64k, "decals.dbufStain",  alloc, barrier);
    const uint32_t db2 = s4.acquireAliased(decRgba8, sz4, align64k, "decals.dbufOrm",    alloc, barrier);
    const uint32_t db3 = s4.acquireAliased(decRgba8, sz4, align64k, "decals.dbufNormal", alloc, barrier);
    const uint32_t do0 = s4.acquireAliased(decRgba8, sz4, align64k, "decals.outDiff",    alloc, barrier);
    const uint32_t do1 = s4.acquireAliased(decR32u,  sz4, align64k, "decals.outNorm",    alloc, barrier);
    const uint32_t do2 = s4.acquireAliased(decRgba8, sz4, align64k, "decals.outOrm",     alloc, barrier);
    s4.release(db0);
    s4.release(db1);
    s4.release(db2);
    s4.release(db3);
    const uint64_t peakAfterDecals = s4.stats().heapHighWater;

    // WetSurfaces immediately aliases the 4 freed DBuffer slots (zero heap growth beyond WorldDecals peak!).
    const uint32_t w0 = s4.acquireAliased(decRgba8, sz4, align64k, "wet.diffuse", alloc, barrier);
    const uint32_t w1 = s4.acquireAliased(decR32u,  sz4, align64k, "wet.normal",  alloc, barrier);
    const uint32_t w2 = s4.acquireAliased(decRgba8, sz4, align64k, "wet.orm",     alloc, barrier);
    require(s4.stats().heapHighWater == peakAfterDecals,
            "WetSurfaces aliases freed WorldDecals DBuffer heap bytes without growing peak VRAM");
    // Once WetSurfaces finishes, WorldDecals outputs release immediately; then WetSurfaces releases after SurfaceRefl.
    s4.release(do0);
    s4.release(do1);
    s4.release(do2);
    s4.release(w0);
    s4.release(w1);
    s4.release(w2);

    // 6-level RGBA16F Bloom chain at 1440p aliases entirely inside the already-allocated transient heap.
    uint32_t bloomSlots[6] = {};
    uint64_t bloomTotal    = 0;
    for(uint32_t i = 0u; i < 6u; ++i) {
      const uint32_t mw = std::max(2560u >> (i + 1u), 1u);
      const uint32_t mh = std::max(1440u >> (i + 1u), 1u);
      const RenderGraph::AttachmentDesc bd{TextureFormat::RGBA16F, mw, mh};
      bloomTotal += bd.estimatedBytes();
      bloomSlots[i] = s4.acquireAliased(bd, bd.estimatedBytes(), align64k, "bloom.mip", alloc, barrier);
      }
    require(s4.stats().heapHighWater == peakAfterDecals,
            "6-level RGBA16F Bloom chain fits entirely inside freed decals/wet physical heap");
    for(uint32_t i = 1u; i < 6u; ++i)
      s4.release(bloomSlots[i]);
    s4.release(bloomSlots[0]);

    const PoolStats st4 = s4.stats();
    require(st4.activeCount == 0u, "Stage 4 transient pool ends frame with 0 active slots");
    require(st4.savedBytes >= 3ull * sz4 + bloomTotal && st4.heapHighWater == peakAfterDecals &&
            st4.heapHighWater < st4.requestedBytes,
            "Stage 4 aliasing saves all WetSurfaces + 6-mip RGBA16F Bloom bytes inside WorldDecals peak heap");

    // Verify TemporalUpscaleDesc Stage 4 contract defaults.
    Tempest::TemporalUpscaleDesc ud;
    require(ud.jitterX == 0.f && ud.jitterY == 0.f && ud.motionScaleX == 1.f && ud.motionScaleY == 1.f &&
            ud.nearPlane == 0.f && ud.farPlane == 0.f && ud.fovY == 0.f &&
            ud.deltaTimeSec == 0.f && ud.preExposure == 1.f && ud.sharpness == 0.f && ud.frameIndex == 0u &&
            ud.maxInputW == 0u && ud.maxInputH == 0u && ud.outputW == 0u && ud.outputH == 0u,
            "TemporalUpscaleDesc defaults match unified upscaler/FrameGen contract");
  }
  }

void aquaticFloraMath() {
  using C = AquaticFlora::Class;
  // Real Gothic aquatic & pond flora textures across NEWWORLD, OLDWORLD & ADDONWORLD
  require(AquaticFlora::classify("NW_MISC_DUCKWEED_01", "NW_MISC_DUCKWEED_01.TGA") == C::Duckweed,
          "NW_MISC_DUCKWEED_01 classifies as Duckweed");
  require(AquaticFlora::classify("NW_MISC_SEEROSE_01", "NW_MISC_SEEROSE_01.TGA") == C::LilyPad,
          "NW_MISC_SEEROSE_01 classifies as LilyPad");
  require(AquaticFlora::classify("NW_MISC_SEEROSE_BLUETE_WEISS_01", "NW_MISC_SEEROSE_BLUETE_WEISS_01.TGA") == C::LilyFlower,
          "SEEROSE_BLUETE_WEISS classifies as LilyFlower");
  require(AquaticFlora::classify("NW_MISC_SEEROSE_BLUETE_ROT_02", "NW_MISC_SEEROSE_BLUETE_ROT_02.TGA") == C::LilyFlower,
          "SEEROSE_BLUETE_ROT classifies as LilyFlower");
  require(AquaticFlora::classify("NW_MISC_GRASS_SPITZEN_01", "NW_MISC_GRASS_SPITZEN_01.TGA") == C::WaterReed,
          "NW_MISC_GRASS_SPITZEN_01 classifies as WaterReed");
  require(AquaticFlora::classify("OW_LOB_BUSH_REED_V1_1", "OW_LOB_BUSH_REED_V1_1.TGA") == C::WaterReed,
          "OW_LOB_BUSH_REED classifies as WaterReed");
  require(AquaticFlora::classify("OW_LOB_BUSH_WATER_V1_1", "OW_LOB_BUSH_WATER_V1_1.TGA") == C::WaterReed,
          "OW_LOB_BUSH_WATER classifies as WaterReed");
  require(AquaticFlora::classify("GENERIC_PLANT", "MOWOREED01.TGA") == C::WaterReed,
          "MOWOREED01.TGA classifies as WaterReed");
  require(AquaticFlora::classify("OWN_AQUATIC_LOTUS_WHITE", "OWN_AQUATIC_LOTUS_WHITE.TGA") == C::LilyFlower,
          "OWN_AQUATIC_LOTUS_WHITE classifies as LilyFlower");
  require(AquaticFlora::classify("OWN_AQUATIC_LILYPAD", "OWN_AQUATIC_LILYPAD.TGA") == C::LilyPad,
          "OWN_AQUATIC_LILYPAD classifies as LilyPad");
  require(AquaticFlora::classify("OWN_AQUATIC_CATTAIL_REED", "OWN_AQUATIC_CATTAIL_REED.TGA") == C::WaterReed,
          "OWN_AQUATIC_CATTAIL_REED classifies as WaterReed");

  // Strict exclusions: dry architecture, housegrass, waterfalls, water planes, terrain & items
  require(AquaticFlora::classify("NW_NATURE_HOUSEGRASS_DECAL_01", "NW_NATURE_HOUSEGRASS_DECAL_01.TGA") == C::None,
          "dry housegrass excluded");
  require(AquaticFlora::classify("NW_MISC_SWAMPWATER_SEA_01", "NW_MISC_SWAMPWATER_SEA_01.TGA") == C::None,
          "water plane excluded");
  require(AquaticFlora::classify("OWODWFALL_WATERFALL_01", "OWODWFALL_WATERFALL_01.TGA") == C::None,
          "waterfall excluded");
  require(AquaticFlora::classify("NW_CITY_WALL_01", "NW_CITY_WALL_01.TGA") == C::None,
          "city wall excluded");
  require(AquaticFlora::classify("ITFO_WATER", "IT_FOOD_01.TGA") == C::None,
          "water bottle item excluded");

  // Grass baked into the world mesh stands in the water; on objects the same texture is dry grass
  require(AquaticFlora::classifyWorldMesh("NW_NATURE_GRASS_DECAL_01", "NW_NATURE_GRASS_DECAL_01.TGA") == C::WaterGrass,
          "grass of the world mesh bends with the stream");
  require(AquaticFlora::classify("NW_NATURE_GRASS_DECAL_01", "NW_NATURE_GRASS_DECAL_01.TGA") == C::None,
          "grass of an object stays dry");

  // ExtraFlags bit packing leaves the other bits alone
  for(uint8_t c = 0; c <= uint8_t(C::WaterGrass); ++c) {
    const uint32_t bits = 0x1u | AquaticFlora::packExtraFlags(static_cast<C>(c));
    require((bits & 0x1u) == 0x1u, "the bit below the class is preserved");
    require(AquaticFlora::unpackClass(bits) == static_cast<C>(c), "AquaticFlora class round-trips");
    }

  // Switch precedence
  AquaticFlora::setSwitch(false);
  require(!AquaticFlora::enabled(), "aquaticFlora ini false");
  AquaticFlora::setBenchSwitch(1);
  require(AquaticFlora::enabled(), "bench aquatic on overrides ini");
  AquaticFlora::setBenchSwitch(0);
  require(!AquaticFlora::enabled(), "bench aquatic off overrides ini");
  AquaticFlora::setBenchSwitch(-1);
  AquaticFlora::setSwitch(true);
  require(AquaticFlora::enabled(), "aquaticFlora restored to true");
  }

void aquaticFieldMath() {
  using HK = AquaticField::HabitatKind;
  using SP = AquaticField::Species;

  // 1. Habitat & obstacle classifiers
  require(AquaticField::classifyHabitat("NW_NATURE_WATERLILI_WHITE_32P.3DS") == HK::WhiteLilySmall,
          "white 32p habitat");
  require(AquaticField::classifyHabitat("NW_NATURE_WATERLILI_WHITE_64P.MRM") == HK::WhiteLilyLarge,
          "white 64p habitat");
  require(AquaticField::classifyHabitat("NW_NATURE_WATERLILI_RED_32P.3DS") == HK::RedLily,
          "red 32p habitat");
  require(AquaticField::classifyHabitat("NW_NATURE_WATERGRASS_02_100P.3DS") == HK::WaterGrassLarge,
          "watergrass 100p habitat");
  require(AquaticField::classifyHabitat("NW_NATURE_WATERGRASS_56P.3DS") == HK::WaterGrassSmall,
          "watergrass 56p habitat");
  require(AquaticField::classifyHabitat("OW_LOB_BUSH_REED_V1.3DS") == HK::CattailReed,
          "reed habitat");
  require(AquaticField::classifyHabitat("OW_LOB_BUSH_WATER_V1.3DS") == HK::WaterBush,
          "water bush habitat");
  require(AquaticField::classifyHabitat("NW_NATURE_PLANT_02.3DS") == HK::None,
          "plant_02 is single obstacle, not compound habitat");
  require(AquaticField::classifyObstacleRadius("NW_NATURE_PLANT_02.3DS") >= 115.f,
          "plant_02 obstacle radius covers full sword-iris reach");
  require(AquaticField::classifyObstacleRadius("NW_CITY_HOUSE_01.3DS") == 0.f,
          "non-aquatic vob has zero obstacle radius");
  require(AquaticField::isDuckweedVisual("NW_NATURE_DUCKWEED_72P.3DS") &&
          AquaticField::isDuckweedVisual("NW_NATURE_DUCKWEED_144P.MRM") &&
          !AquaticField::isDuckweedVisual("NW_NATURE_WATERLILI_WHITE_32P.3DS"),
          "duckweed visual classifier matches 72p and 144p only");
  require(AquaticField::FloatingSeatOffsetCm > AquaticField::DuckweedSeatOffsetCm + 1.0f,
          "floating lily pads seat strictly above duckweed across all worlds");

  // 2. WaterMap::nearest exact waterline & distance query
  asset::WorldMesh lakeMesh;
  lakeMesh.materials.resize(1);
  lakeMesh.materials[0].group = asset::MaterialGroup::WATER;
  lakeMesh.vertices = {{-2000.f, 3977.9f, -2000.f}, {2000.f, 3977.9f, -2000.f}, {2000.f, 3977.9f, 2000.f}, {-2000.f, 3977.9f, 2000.f}};
  lakeMesh.polygons.vertex_indices   = {0, 1, 2, 0, 2, 3};
  lakeMesh.polygons.material_indices = {0, 0};
  std::array<WaterMap::Cell, 1> lakeCell;
  lakeCell[0].add(lakeMesh);
  const auto lake = WaterMap::build(lakeCell);
  float wy = 0.f, wd = 999.f;
  require(lake->nearest(100.f, -200.f, 200.f, wy, wd), "interior point hits water");
  require(std::abs(wy - 3977.9f) < 0.05f && wd < 0.01f, "exact waterY and dist==0 over lake");
  require(!lake->nearest(3000.f, 0.f, 200.f, wy, wd), "far dry land returns false");

  // 3. World-space deconfliction across heavily overlapping multi-vob habitats (reproducing Xardas lake!)
  std::vector<AquaticField::HabitatInput> habs = {
    {Vec3(  0.f, 4011.f,   0.f), 0.2f, 1.0f, HK::WhiteLilySmall,  0u},
    {Vec3(280.f, 4012.f, 220.f), 1.1f, 1.0f, HK::WhiteLilySmall,  0u}, // overlapping white lily vob!
    {Vec3(-260.f, 4012.f, 180.f), 0.7f, 1.0f, HK::RedLily,        0u}, // overlapping red lily vob!
    {Vec3(-160.f, 4008.f,  80.f), 0.0f, 1.0f, HK::WaterGrassLarge, 0u}, // watergrass overlapping lilies!
    {Vec3(-480.f, 4005.f, -180.f), 0.4f, 1.0f, HK::CattailReed,   0u},
    };
  std::vector<AquaticField::ObstacleInput> obs = {
    {  0.f, -420.f, 220.f, 1u}, // waterfall plunge impact zone
    {260.f, -180.f, 122.f, 1u}, // standalone NW_NATURE_PLANT_02 sword-iris rosette
    };

  AquaticField::WaterQueryFn waterQ = [&](float x, float z, float maxD, float& outY, float& outD) {
    return lake->nearest(x, z, maxD, outY, outD);
    };
  AquaticField::BedQueryFn bedQ = [](float x, float z, float /*refY*/, float& outBedY) {
    // Dry boulder sticking out of water around (320, 260)
    if(std::hypot(x - 320.f, z - 260.f) < 95.f) {
      outBedY = 4030.f;
      return true;
      }
    outBedY = 3900.f; // 77.9 cm water depth everywhere else
    return true;
    };

  const auto planA = AquaticField::plan(habs, obs, waterQ, bedQ);
  require(planA.size() >= 25u, "planner populates emergent and floating plants across overlapping habitats");

  size_t emergentN = 0u, floatingN = 0u;
  for(const auto& p : planA) {
    if(p.layer == 2u) {
      ++emergentN;
      } else {
      ++floatingN;
      // Every floating pad/lotus seated strictly on the exact water height + FloatingSeatOffsetCm
      require(std::abs(p.pos.y - (3977.9f + AquaticField::FloatingSeatOffsetCm)) < 0.05f,
              "floating plant seated on exact local waterY");
      // Never clips into the dry boulder at (320, 260)
      require(std::hypot(p.pos.x - 320.f, p.pos.z - 260.f) >= 95.f,
              "floating plant clears dry rock sticking above water");
      }
    // Every plant strictly clears every Layer 1 obstacle (waterfall plunge & plant_02)
    for(const auto& o : obs) {
      const float gap = (p.layer == 2u) ? AquaticField::GapEmergentToObstacleCm
                                        : AquaticField::GapFloatingToObstacleCm;
      const float dist = std::hypot(p.pos.x - o.x, p.pos.z - o.z);
      require(dist + 0.01f >= p.reservedCm + o.radiusCm + gap,
              "zero overlap with waterfall plunge and plant_02 obstacles");
      }
    }
  require(emergentN >= 6u && floatingN >= 15u, "both emergent tussocks and floating lilies coexist cleanly");

  // Strict pairwise non-overlap across ALL placed plants (0 reed-through-lily, 0 pad-on-pad, 0 reed-on-reed!)
  for(size_t i = 0; i < planA.size(); ++i) {
    for(size_t j = i + 1; j < planA.size(); ++j) {
      const auto& a = planA[i];
      const auto& b = planA[j];
      const float dist = std::hypot(a.pos.x - b.pos.x, a.pos.z - b.pos.z);
      const float minPhysical = a.reachCm + b.reachCm;
      require(dist > minPhysical + 6.f,
              "strict physical non-overlap with generous breathing room between every pair of plants");
      if(a.layer != b.layer) {
        // Cross-layer (emergent blade reach vs floating pad rim) must clear full wind sway + gap!
        require(dist + 0.01f >= a.reservedCm + b.reservedCm + AquaticField::GapFloatingToEmergentCm,
                "emergent blade tips + wind sway strictly clear every floating lily pad");
        }
      }
    }

  // 4. Determinism independent of habitat input order (chunk streaming order invariance)
  std::vector<AquaticField::HabitatInput> reversed(habs.rbegin(), habs.rend());
  const auto planB = AquaticField::plan(reversed, obs, waterQ, bedQ);
  require(planA.size() == planB.size(), "reversed habitat order yields identical count");
  for(size_t i = 0; i < planA.size(); ++i) {
    require(planA[i].species == planB[i].species &&
            std::abs(planA[i].pos.x - planB[i].pos.x) < 1e-3f &&
            std::abs(planA[i].pos.z - planB[i].pos.z) < 1e-3f,
            "planner is 100% deterministic independent of chunk load order");
    }

  // 5. All single-species mesh names & positive reach bounds present
  for(uint8_t s = 0; s < uint8_t(SP::Count); ++s) {
    const auto sp = static_cast<SP>(s);
    require(AquaticField::speciesReachCm(sp) > 0.f, "positive reach radius");
    require(std::string_view(AquaticField::speciesMeshName(sp)).find("OWN_AQ_") == 0u,
            "single-species mesh name prefixed OWN_AQ_");
    }
  }

void forestFieldMath() {
  using HK = ForestField::HabitatKind;
  using SP = ForestField::Species;

  // 1. All 20 terrestrial undergrowth habitat classifiers & non-forest exclusions
  require(ForestField::classifyHabitat("NW_NATURE_LONG_BUSH_360P.3DS") == HK::BushHedgerow, "long bush 360p");
  require(ForestField::classifyHabitat("NW_NATURE_BUSH_120P.MRM") == HK::BushBelt, "bush 120p");
  require(ForestField::classifyHabitat("NW_NATURE_BUSH_300P.3DS") == HK::BushDense, "bush 300p");
  require(ForestField::classifyHabitat("NW_NATURE_BUSH_56P.3DS") == HK::BushMedium, "bush 56p");
  require(ForestField::classifyHabitat("NW_NATURE_BUSH_60P.3DS") == HK::BushCompact, "bush 60p");
  require(ForestField::classifyHabitat("NW_NATURE_BUSH_01.3DS") == HK::BushCompact, "bush 01");
  require(ForestField::classifyHabitat("OW_LOB_BUSH_V5.3DS") == HK::BushCompact, "ow_lob v5");
  require(ForestField::classifyHabitat("OW_LOB_BUSH_V4.3DS") == HK::BushCompact, "ow_lob v4");
  require(ForestField::classifyHabitat("NW_NATURE_BUSH_25P.3DS") == HK::BushSapling, "bush 25p");
  require(ForestField::classifyHabitat("OW_NATURE_BUSH_01.3DS") == HK::BushSapling, "ow bush 01");
  require(ForestField::classifyHabitat("OW_NATURE_BUSH_02.3DS") == HK::BushSprawling, "ow bush 02");
  require(ForestField::classifyHabitat("OW_LOB_BUSH_V7.3DS") == HK::BushSprawling, "ow_lob v7");
  require(ForestField::classifyHabitat("NW_NATURE_FARNTEPPICH_306P.3DS") == HK::FernCarpet, "farnteppich 306p");
  require(ForestField::classifyHabitat("NW_NATURE_FARNTEPPICH_612P.3DS") == HK::FernCarpetLarge, "farnteppich 612p");
  require(ForestField::classifyHabitat("NW_NATURE_FARN_102P.3DS") == HK::FernCluster, "farn 102p");
  require(ForestField::classifyHabitat("NW_NATURE_FARN_SMALL_102P.3DS") == HK::FernSmall, "farn small");
  require(ForestField::classifyHabitat("NW_NATURE_FARN_BIG_01.3DS") == HK::FernBracken, "farn big");
  require(ForestField::classifyHabitat("NW_NATURE_PLANT_03.3DS") == HK::None, "wheat sheaves excluded from forest");
  require(ForestField::classifyHabitat("OW_LOB_BUSH_V8.3DS") == HK::FernCreeping, "ow_lob v8");
  require(ForestField::classifyHabitat("NW_NATURE_GRASSGROUP_01.3DS") == HK::GrassGroup, "grassgroup 01");

  // Aquatic & non-undergrowth meshes must NOT be adopted by ForestField
  require(ForestField::classifyHabitat("NW_NATURE_WATERLILI_WHITE_32P.3DS") == HK::None, "aquatic lily excluded");
  require(ForestField::classifyHabitat("OW_LOB_BUSH_REED_V1.3DS") == HK::None, "aquatic reed excluded");
  require(ForestField::classifyHabitat("NW_NATURE_TREE_01.3DS") == HK::None, "tree not undergrowth habitat");
  require(ForestField::classifyObstacleRadius("NW_NATURE_TREE_01.3DS") >= 75.f, "tree trunk obstacle radius");
  require(ForestField::classifyObstacleRadius("NW_NATURE_TANNE_111P.3DS") >= 75.f, "conifer trunk obstacle");
  require(ForestField::classifyObstacleRadius("NW_NATURE_TREE_STUMP_01.3DS") >= 65.f, "stump obstacle radius");
  require(ForestField::classifyObstacleRadius("NW_NATURE_BOULDER_01.3DS") >= 85.f, "boulder obstacle radius");
  require(ForestField::classifyObstacleRadius("NW_CITY_HOUSE_01.3DS") == 0.f, "house not tree obstacle");

  // 2. Heavy stacked-vob thicket + fern carpet + grassgroup + tree trunk + water pond + steep cliff
  std::vector<ForestField::HabitatInput> habs;
  for(int i = 0; i < 8; ++i)
    habs.push_back({Vec3(float(i * 35), 100.f, float((i % 3) * 30)), 0.3f * float(i), 1.0f, HK::BushDense, 0u});
  habs.push_back({Vec3(450.f, 100.f,  120.f), 0.5f, 1.0f, HK::BushHedgerow, 0u});
  habs.push_back({Vec3(320.f, 100.f, -420.f), 0.2f, 1.0f, HK::FernCarpet,   0u});
  habs.push_back({Vec3(120.f, 100.f,  460.f), 0.8f, 1.0f, HK::GrassGroup,   0u});

  std::vector<ForestField::ObstacleInput> obs = {
    {180.f,  80.f, 75.f, 1u}, // oak tree trunk inside thicket
    {380.f, -90.f, 65.f, 1u}, // stump inside fern carpet
    };

  // Gentle 10% forest hillside with a steep cliff strip (x > 650) and a pond around (-120, -180)
  ForestField::GroundQueryFn groundQ = [](float x, float z, float /*refY*/, float& outY, Vec3& outN) {
    if(x > 650.f) {
      outY = 100.f + (x - 650.f) * 2.5f;
      outN = Vec3(-0.92f, 0.38f, 0.f); // steep cliff (normal.y < MinGroundNormalY)
      return true;
      }
    outY = 100.f + 0.08f * x + 0.05f * z;
    outN = Vec3(-0.08f, 0.995f, -0.05f);
    return true;
    };
  ForestField::WaterQueryFn waterQ = [](float x, float z, float maxD, float& outWY, float& outD) {
    const float d = std::max(0.f, std::hypot(x + 120.f, z + 180.f) - 160.f);
    if(d <= maxD) {
      outWY = 135.f;
      outD  = d;
      return true;
      }
    return false;
    };

  const auto planA = ForestField::plan(habs, obs, groundQ, waterQ);
  require(planA.size() >= 10u, "planner populates both shrubs and ground ferns/grass");

  size_t shrubsN = 0u, groundN = 0u;
  for(const auto& p : planA) {
    if(p.layer == 2u) ++shrubsN; else ++groundN;
    // Steep cliff rejected
    require(p.pos.x <= 650.f, "no plant placed on steep cliff");
    // Water pond rejected
    require(std::hypot(p.pos.x + 120.f, p.pos.z + 180.f) >= 160.f, "no plant placed inside pond");
    // Grounded strictly on sloped terrain (shrubs gy - 2 cm; ground rosettes lifted slightly by slope)
    const float groundY = 100.f + 0.08f * p.pos.x + 0.05f * p.pos.z;
    const float expectedY = (p.layer == 2u)
                              ? (groundY - 2.f)
                              : (groundY + 2.f + p.reachCm * (1.f - 0.995f) * 0.28f);
    require(std::abs(p.pos.y - expectedY) < 0.1f, "plant seated cleanly on sloped terrain");
    // Clears every tree trunk & stump obstacle
    for(const auto& o : obs) {
      const float gap = (p.layer == 2u) ? ForestField::GapBushToObstacleCm
                                        : ForestField::GapGroundToObstacleCm;
      const float dist = std::hypot(p.pos.x - o.x, p.pos.z - o.z);
      require(dist + 0.01f >= p.reservedCm + o.radiusCm + gap, "zero overlap with tree trunks");
      }
    }
  require(shrubsN >= 3u && groundN >= 6u, "both woody shrubs and ferns/grass coexist cleanly");

  // Strict pairwise core non-overlap across ALL placed shrubs, ferns, and grass tufts (zero trunk/stem clipping even in 8-stack!)
  for(size_t i = 0; i < planA.size(); ++i) {
    for(size_t j = i + 1; j < planA.size(); ++j) {
      const auto& a = planA[i];
      const auto& b = planA[j];
      const float dist = std::hypot(a.pos.x - b.pos.x, a.pos.z - b.pos.z);
      require(dist > a.coreCm + b.coreCm + 6.f,
              "strict core non-overlap + wind sway buffer between every pair of forest plants");
      }
    }

  // 2b. Single-bush 1-to-1 scale & position preservation (no invented companion ferns!)
  {
    std::vector<ForestField::HabitatInput> solo = {
      {Vec3(50.f, 100.f, 60.f), 0.f, 1.35f, HK::BushDense, 42u},
      };
    const auto soloPlan = ForestField::plan(solo, {}, groundQ, waterQ);
    require(soloPlan.size() == 1u, "single bush vob produces exactly 1 bush and 0 invented ferns");
    require(soloPlan[0].species == SP::BushHazel, "NW_NATURE_BUSH_300P preserves drooping mound species");
    require(soloPlan[0].scale >= 1.25f && soloPlan[0].scale <= 1.50f, "single bush inherits original vob scale");
    require(std::hypot(soloPlan[0].pos.x - 50.f, soloPlan[0].pos.z - 60.f) < 1e-3f,
            "single bush anchors strictly at authored vob center");
  }

  // 2c. Height-priority ordering: a tall 5.4 m BushSapling beats an adjacent 1.5 m BushDense even at larger X!
  {
    std::vector<ForestField::HabitatInput> prio = {
      {Vec3(100.f, 100.f, 100.f), 0.f, 1.0f, HK::BushDense,   1u}, // smaller X, low 1.5 m bush
      {Vec3(180.f, 100.f, 120.f), 0.f, 1.0f, HK::BushSapling, 2u}, // larger X, tall 5.4 m shrub (82 cm away)
      };
    const auto prioPlan = ForestField::plan(prio, {}, groundQ, waterQ);
    require(!prioPlan.empty() && prioPlan[0].species == SP::BushSapling,
            "taller BushSapling takes priority over smaller adjacent BushDense regardless of X coordinate");
  }

  // 3. Determinism independent of habitat load order
  std::vector<ForestField::HabitatInput> reversed(habs.rbegin(), habs.rend());
  const auto planB = ForestField::plan(reversed, obs, groundQ, waterQ);
  require(planA.size() == planB.size(), "reversed habitat order yields identical count");
  for(size_t i = 0; i < planA.size(); ++i) {
    require(planA[i].species == planB[i].species &&
            std::abs(planA[i].pos.x - planB[i].pos.x) < 1e-3f &&
            std::abs(planA[i].pos.z - planB[i].pos.z) < 1e-3f,
            "forest planner is 100% deterministic independent of streaming order");
    }

  // 4. All 12 single-species mesh names & positive reach bounds present
  for(uint8_t s = 0; s < uint8_t(SP::Count); ++s) {
    const auto sp = static_cast<SP>(s);
    require(ForestField::speciesReachCm(sp) > 0.f, "positive forest species reach");
    require(std::string_view(ForestField::speciesMeshName(sp)).find("OWN_FF_") == 0u,
            "single-species mesh name prefixed OWN_FF_");
    }
  }

// The scale by the GPU time (dynamicscale.h) against scenes with a constant and a per-pixel part of the time
struct ScaleRun {
  DynamicScale::Controller ctl;
  float    ms      = 0;  // the wall clock
  uint32_t frame   = 0;
  float    pending[2] = {}; // the results come two frames late, as with two frames in flight

  // `cost(scale)` is the GPU time of a frame; returns the share of the frames over the target after `skipMs`
  template<class F>
  float run(float forMs, float targetMs, float skipMs, F cost) {
    const float from = ms;
    uint32_t    over = 0, all = 0;
    while(ms-from<forMs) {
      const float gpu   = cost(ctl.scale());
      const float frame_ = std::max(gpu, 8.33f);
      ctl.addSample(pending[frame&1u], frame_);
      pending[frame&1u] = gpu;
      ++frame;
      ms += frame_;
      if(ms-from>skipMs) {
        ++all;
        over += gpu>targetMs*DynamicScale::Controller::OverShare ? 1u : 0u;
        }
      }
    return all==0 ? 0.f : float(over)/float(all);
    }
  };

// The pages of Device::keepImageMemory under the changes of the dynamic scale: the targets of the new level are made
// while the old ones wait two frames for the GPU, so the pages hold two sets of the largest one and no more.
void keptImagePages() {
  struct Driver {
    using DeviceMemory = uint32_t;
    size_t   allocs = 0, frees = 0;
    uint32_t next   = 0;
    uint32_t alloc(size_t, uint32_t)          { ++allocs; return ++next; }
    void     free (uint32_t, size_t, uint32_t) { ++frees; }
    };
  using Pages = Tempest::Detail::DeviceAllocator<Driver>;

  {
    Driver driver;
    Pages pages(driver);
    const auto first  = pages.alloc(96, 1, 0, 0, false, 128, true);
    const auto second = pages.alloc(64, 1, 0, 0, false, 128, true);
    const auto small  = pages.alloc(32, 1, 0, 0, false, 128, true);
    const auto large  = pages.alloc(64, 1, 0, 0, false, 128, true);
    require(small.page==first.page && large.page==second.page && driver.allocs==2,
            "oldest first keeps the newest buffer page available for a large request");
    }

  // bytes per pixel of the main targets and of the half-size ones, at 2560x1440
  const size_t full[] = {4,4,4,4,4,4,4,4,4,2,8,8,8,8,8,8,1,1,4,4,4,4,4};
  const size_t half[] = {1,4,8,8,8,4,4,8,8};
  const size_t align  = 64*1024;
  auto make = [&](Pages& pages, float scale) {
    std::vector<Pages::Allocation> set;
    const size_t px = size_t(2560.f*scale)*size_t(1440.f*scale);
    for(size_t b:full)
      set.push_back(pages.alloc(px*b,align,0,0,false));
    for(size_t b:half)
      set.push_back(pages.alloc(px*b/4,align,0,0,false));
    set.push_back(pages.alloc(px*12,1024*1024,0,0,false)); // a transient heap: its alignment leaves gaps
    require(set.back().offset%(1024*1024)==0, "a transient heap has its own alignment");
    for(size_t i=0; i<set.size(); ++i) {
      require(set[i].page!=nullptr && set[i].offset%align==0, "a target of the new scale has aligned memory");
      for(size_t r=0; r<i; ++r)
        require(set[i].page!=set[r].page || set[i].offset>=set[r].offset+set[r].size || set[r].offset>=set[i].offset+set[i].size,
              "targets of one scale do not overlap");
      }
    return set;
    };

  Driver driver;
  {
    Pages pages(driver);
    pages.setKeepEmpty(true);
    auto         cur      = make(pages,DynamicScale::Ladder.back());
    const size_t oneSet   = pages.usage().used;
    uint32_t     rnd      = 1;
    for(int change=0; change<400; ++change) {
      rnd = rnd*1664525u + 1013904223u;
      auto next = make(pages,DynamicScale::Ladder[(rnd>>16)%DynamicScale::Ladder.size()]);
      for(auto& a:cur)
        pages.free(a);
      cur = std::move(next);
      }
    require(driver.frees==0, "a change of the scale gives no memory back to the driver");
    require(pages.usage().held<=oneSet*2+Pages::DEFAULT_PAGE_SIZE,
            "the kept pages hold two sets of the largest scale and at most a page more, in any order of the changes");
    for(auto& a:cur)
      pages.free(a);
    require(pages.usage().used==0 && pages.usage().held>0, "empty pages stay");
    const size_t allocs = driver.allocs;
    std::vector<Pages::Allocation> whole;
    for(size_t i=pages.usage().pages; i>0; --i)
      whole.push_back(pages.alloc(Pages::DEFAULT_PAGE_SIZE,align,0,0,false));
    require(driver.allocs==allocs, "an empty page is whole again: no gap is lost to alignment");
    for(auto& a:whole)
      pages.free(a);
    pages.setKeepEmpty(false);
    require(pages.usage().pages==0 && driver.frees==driver.allocs, "switched off, the pages go back");
  }
  require(driver.frees==driver.allocs, "no page is lost or freed twice");
  }

void dynamicScaleMath() {
  using namespace DynamicScale;
  const auto scene = [](float fixed, float perPixel) {
    return [=](float s) { return fixed + perPixel*s*s; };
    };
  const auto near = [](float a, float b, float e) { return std::abs(a-b)<=e; };
  Config cfg;

  // the prediction against the measured run through the forest: 22.86, 17.18, 12.90 ms at 1, 0.75, 0.5
  require(std::abs(predictMs(22.86f,1.f,0.75f,0.42f)-17.18f)<0.2f, "the time between two scales is a line in the pixels");
  require(predictMs(22.86f,1.f,0.5f,FixedShareDown)>12.90f, "down expects less relief than measured");
  require(predictMs(12.90f,0.5f,0.75f,FixedShareUp)>17.18f, "up expects more cost than measured");

  { // a frame that fits stays sharp: up to the ceiling, one level at a time, and no more changes
    ScaleRun r; r.ctl.configure(cfg);
    require(near(r.ctl.scale(), 2.f/3.f, 1e-4f), "the start is the accepted share");
    r.run(20000, cfg.targetMs, 0, scene(2.f,3.f));
    require(near(r.ctl.scale(), 5.f/6.f, 1e-4f), "a light scene goes up to the ceiling");
    require(r.ctl.changes()==2, "one level at a time");
    r.run(60000, cfg.targetMs, 0, scene(2.f,3.f));
    require(r.ctl.changes()==2, "a light scene stays there");
    }
  { // a heavy scene goes under the target at once, by one jump, and stays
    ScaleRun r; r.ctl.configure(cfg);
    r.run(4000, cfg.targetMs, 0, scene(2.f,3.f));
    const float before = r.ms;
    const float over   = r.run(30000, cfg.targetMs, 600, scene(3.6f,13.f));
    require(over<0.01f, "under the target 0.6 s after the load has grown");
    require(r.ms>before && near(r.ctl.scale(), 0.5f, 1e-4f), "the level the scene needs");
    const uint32_t n = r.ctl.changes();
    r.run(60000, cfg.targetMs, 0, scene(3.6f,13.f));
    require(r.ctl.changes()==n, "no way up where the next level does not fit");
    }
  { // a scene that does not fit anywhere: the floor, without a flicker of levels
    ScaleRun r; r.ctl.configure(cfg);
    r.run(60000, cfg.targetMs, 0, scene(9.6f,13.3f));
    require(near(r.ctl.scale(), 0.5f, 1e-4f), "the floor");
    require(r.ctl.changes()==1, "one change to the floor");
    }
  { // single spikes (a rebuild of the static shadows on every tenth frame) are not a load
    ScaleRun r; r.ctl.configure(cfg);
    uint32_t i = 0;
    r.run(30000, cfg.targetMs, 0, [&](float s) { return 4.f + 6.f*s*s + ((++i)%10==0 ? 25.f : 0.f); });
    require(r.ctl.changes()==0, "spikes change nothing");
    }
  { // a load that swings across the edge between two levels: the way up waits longer every time
    ScaleRun r; r.ctl.configure(cfg);
    r.run(240000, cfg.targetMs, 0, [&](float s) {
      const bool heavy = (uint32_t(r.ms)/5000u)%2u!=0;
      return (heavy ? 3.6f : 2.4f) + (heavy ? 10.f : 6.f)*s*s;
      });
    require(r.ctl.changes()<=32, "a swinging load changes the scale at most every 7.5 s");
    }
  { // the time is the wait for a 60 Hz screen, whatever the scale: back to the sharper level, with longer pauses
    ScaleRun r; r.ctl.configure(cfg);
    float sharp = 0, all = 0;
    r.run(120000, cfg.targetMs, 0, [&](float s) { all += 1; sharp += s>0.6f ? 1.f : 0.f; return 16.6f; });
    require(sharp/all>0.95f, "no relief: the sharp level is kept");
    require(r.ctl.changes()<=8, "no relief: few attempts");
    }
  { // A nearly fixed cost triggers a failed downshift. Only a retry in the same view should wait.
    ScaleRun r; r.ctl.configure(cfg);
    r.run(1000, cfg.targetMs, 0, scene(9.f,0.5f));
    require(r.ctl.changes()==2 && near(r.ctl.scale(), 2.f/3.f, 1e-4f), "little relief restores the sharp level");
    auto cut = r;
    cut.ctl.dropSamples();
    cut.run(2000, cfg.targetMs, 0, scene(3.6f,13.f));
    require(near(cut.ctl.scale(), 0.5f, 1e-4f), "a cut clears the old view's downshift pause");
    r.run(6000, cfg.targetMs, 0, scene(2.f,3.f));
    require(near(r.ctl.scale(), 5.f/6.f, 1e-4f), "recovery does not wait for a downshift retry");
    }
  { // the limits
    Config c; c.minScale = 0.6f; c.maxScale = 0.7f;
    ScaleRun r; r.ctl.configure(c);
    r.run(30000, c.targetMs, 0, scene(9.6f,13.3f));
    r.run(30000, c.targetMs, 0, scene(1.f,1.f));
    require(near(r.ctl.scale(), 2.f/3.f, 1e-4f) && r.ctl.changes()==0, "one level between the limits");
    require(!r.ctl.addSample(0.f,8.f) && !r.ctl.addSample(NAN,8.f), "a bad sample is no sample");
    }
  }

int main() {
  try {
    jitterSequence();
    upscaleSequence();
    upscaleTaps();
    upscaleShares();
    upscaleDepth();
    dynamicScaleMath();
    keptImagePages();
    staticCamera();
    movingCamera();
    cameraJump();
    motionResidual();
    reactiveWeights();
    antiFlickerCap();
    antiFlickerApart();
    specularAaMath();
    tonemapMath();
    reflectionsMath();
    vsmLampShadowMath();
    gradingMath();
    dofMath();
    skinSssMath();
    wetnessMath();
    parallaxMath();
    volumetricLightsMath();
    volumetricCloudsMath();
    waterShoreMath();
    motionBlurMath();
    landscapeBlendMath();
    waterfallsMath();
    foliageAutoMath();
    windowAutoAndFlameMath();
    hearthFireMath();
    riverFlowMath();
    renderGraphMath();
    aquaticFloraMath();
    aquaticFieldMath();
    forestFieldMath();
    std::cout << "{\"test\":\"taa\",\"passed\":true,\"assertions\":" << assertions << "}\n";
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "taa test failed: " << e.what() << '\n';
    return 1;
    }
  }
