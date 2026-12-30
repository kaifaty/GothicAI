#include "taa.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

namespace {
// column-major like Tempest::Matrix4x4: m[column][row]; doubles keep the reprojection exact enough to
// give a camera that stands still a zero offset of the history at any resolution
struct Mat {
  double m[4][4] = {};
  };

Mat toMat(const Matrix4x4& a) {
  Mat r;
  for(int c=0; c<4; ++c)
    for(int i=0; i<4; ++i)
      r.m[c][i] = double(a.at(c,i));
  return r;
  }

Matrix4x4 toMatrix(const Mat& a) {
  Matrix4x4 r;
  for(int c=0; c<4; ++c)
    for(int i=0; i<4; ++i)
      r.set(c,i,float(a.m[c][i]));
  return r;
  }

Mat mul(const Mat& a, const Mat& b) {
  Mat r;
  for(int c=0; c<4; ++c)
    for(int i=0; i<4; ++i) {
      double s = 0;
      for(int k=0; k<4; ++k)
        s += a.m[k][i]*b.m[c][k];
      r.m[c][i] = s;
      }
  return r;
  }

Mat translation(double x, double y, double z) {
  Mat r;
  for(int i=0; i<4; ++i)
    r.m[i][i] = 1;
  r.m[3][0] = x;
  r.m[3][1] = y;
  r.m[3][2] = z;
  return r;
  }

// Gauss-Jordan with partial pivoting; a singular matrix gives identity (no reprojection rather than NaN)
Mat inverse(const Mat& src) {
  double a[4][8] = {};
  for(int i=0; i<4; ++i) {
    for(int j=0; j<4; ++j)
      a[i][j] = src.m[j][i]; // row i, column j
    a[i][4+i] = 1;
    }
  for(int col=0; col<4; ++col) {
    int piv = col;
    for(int i=col+1; i<4; ++i)
      if(std::abs(a[i][col])>std::abs(a[piv][col]))
        piv = i;
    if(std::abs(a[piv][col])<1e-300)
      return translation(0,0,0);
    if(piv!=col)
      for(int j=0; j<8; ++j)
        std::swap(a[piv][j],a[col][j]);
    const double k = 1.0/a[col][col];
    for(int j=0; j<8; ++j)
      a[col][j] *= k;
    for(int i=0; i<4; ++i) {
      if(i==col)
        continue;
      const double f = a[i][col];
      if(f==0)
        continue;
      for(int j=0; j<8; ++j)
        a[i][j] -= f*a[col][j];
      }
    }
  Mat r;
  for(int i=0; i<4; ++i)
    for(int j=0; j<4; ++j)
      r.m[j][i] = a[i][4+j];
  return r;
  }
}

float Taa::halton(uint32_t index, uint32_t base) {
  float f = 1, r = 0;
  while(index>0) {
    f /= float(base);
    r += f*float(index%base);
    index /= base;
    }
  return r;
  }

Vec2 Taa::jitterPx(uint32_t frame, uint32_t phases) {
  // from 1: index 0 of Halton is 0 in both dimensions, a corner of the pixel
  const uint32_t i = frame%std::max(phases,1u) + 1;
  return Vec2(halton(i,2) - 0.5f, halton(i,3) - 0.5f);
  }

uint32_t Taa::upscalePhases(uint32_t inW, uint32_t inH, uint32_t outW, uint32_t outH) {
  const double in  = double(std::max(inW,1u))*double(std::max(inH,1u));
  const double out = double(outW)*double(outH);
  // a hair below the integer: 2x by the area is 32 phases, not 33 from a rounding of the sizes
  const double n   = std::ceil(8.0*out/in - 1e-3);
  return uint32_t(std::clamp(n, double(Phases), 1024.0));
  }

float Taa::upscaleMipBias(uint32_t inW, uint32_t outW) {
  if(inW==0 || outW==0)
    return 0;
  return float(std::log2(double(inW)/double(outW)) - 1.0);
  }

Taa::UpscaleTap Taa::upscaleTap(uint32_t outX, uint32_t outY, uint32_t outW, uint32_t outH,
                                uint32_t inW, uint32_t inH, const Vec2& jitter) {
  // the picture is moved by +jitter: the point at the output pixel's centre lies at uv*in + jitter of the input
  const float px = (float(outX) + 0.5f)/float(std::max(outW,1u))*float(inW) + jitter.x;
  const float py = (float(outY) + 0.5f)/float(std::max(outH,1u))*float(inH) + jitter.y;
  UpscaleTap t;
  t.x      = std::clamp(int32_t(std::floor(px)), 0, int32_t(std::max(inW,1u)) - 1);
  t.y      = std::clamp(int32_t(std::floor(py)), 0, int32_t(std::max(inH,1u)) - 1);
  t.offset = Vec2(float(t.x) + 0.5f - px, float(t.y) + 0.5f - py);
  return t;
  }

float Taa::upscaleConfidence(const Vec2& offset, float scaleX, float scaleY, float kernel) {
  const float dx = offset.x*scaleX, dy = offset.y*scaleY;
  return std::exp(-kernel*(dx*dx + dy*dy));
  }

Taa::UpscaleShare Taa::upscaleShare(float conf, float gathered, float wMax, float moved, float clipTrust, float mask) {
  const float wH = std::min(std::max(gathered, 0.f), wMax)/(1.f + clipTrust*moved);
  const float kS = std::clamp(mask*UpscaleMaskSmooth, 0.f, 1.f);
  UpscaleShare r;
  r.share  = conf/(conf + wH + 1e-4f);
  r.share  = r.share + (1.f/(1.f + wMax) - r.share)*kS;
  r.share  = r.share + (1.f - r.share)*mask;
  r.weight = std::max(std::min(wH + conf, wMax)*(1.f - kS), UpscaleWeightInit);
  return r;
  }

float Taa::upscaleAntiFlickerBoost(float wBase, uint32_t phases, float strength) {
  if(strength<=0.f || wBase<=0.f)
    return 0.f;
  if(phases<=Phases)
    return wBase*0.5f*strength;
  const float phaseScale = std::clamp(float(phases)/float(Phases), 1.f, 4.f);
  return wBase*(phaseScale - 1.f)*strength;
  }

float Taa::temporalBoxDecay(float strength) {
  return AntiFlickerBoxDecay*std::clamp(strength, 0.f, 1.f);
  }

float Taa::temporalStaticClip(float strength) {
  return 1.f + (AntiFlickerStaticClip - 1.f)*std::clamp(strength, 0.f, 1.f);
  }

float Taa::temporalStaticDecay(float strength) {
  return AntiFlickerStaticDecay*std::clamp(strength, 0.f, 1.f);
  }

float Taa::temporalWeightCap(float wBase, float wBoost, float contrast, float cLo, float cHi,
                             float move, float moveWeight) {
  const float span = std::max(cHi - cLo, 1e-5f);
  const float u    = std::clamp((contrast - cLo)/span, 0.f, 1.f);
  const float t    = u*u*(3.f - 2.f*u);
  const float wSt  = wBase + std::max(wBoost, 0.f)*t;
  const float m    = std::clamp(move, 0.f, 1.f);
  return wSt + (moveWeight - wSt)*m;
  }

float Taa::boxDistance(const Tempest::Vec3& c, const Tempest::Vec3& ext, const Tempest::Vec3& p) {
  const float floor = AntiFlickerApartFloor*std::max(c.x, p.x) + 1e-5f;
  return std::max({std::abs(p.x - c.x)/std::max(ext.x, floor),
                   std::abs(p.y - c.y)/std::max(ext.y, floor),
                   std::abs(p.z - c.z)/std::max(ext.z, floor)});
  }

float Taa::historyApart(float distance) {
  const float u = std::clamp((distance - AntiFlickerApartLo)/(AntiFlickerApartHi - AntiFlickerApartLo), 0.f, 1.f);
  return u*u*(3.f - 2.f*u);
  }

float Taa::temporalClipTrust(float clipTrust, float wBase, float wCap) {
  if(clipTrust<=0.f)
    return 0.f;
  const float scale = std::max(wCap/std::max(wBase, 1.f), 1.f);
  return clipTrust*scale;
  }

float Taa::upscaleMoveConf(float share, float wMax) {
  const float s = std::clamp(share, 0.f, 0.95f);
  return wMax*s/(1.f - s);
  }

float Taa::upscaleConfInMotion(float conf, float moveConf, float move, float hidden) {
  const float moving = conf + (moveConf - conf)*std::clamp(move, 0.f, 1.f);
  return moving + (1.f - moving)*std::clamp(hidden, 0.f, 1.f);
  }

float Taa::upscaleDepthSlope(float invWNear, float invWFar) {
  return std::clamp(invWNear/std::max(invWFar, 1e-12f) - 1.f, 0.f, 0.25f);
  }

float Taa::upscaleHistSharp(float sharp, uint32_t inW, uint32_t outW) {
  const float scale = float(outW)/float(std::max(inW, 1u));
  const float k     = std::clamp((scale - 1.5f)/0.5f, 0.f, 1.f);
  return 0.5f + (sharp - 0.5f)*k;
  }

float Taa::internalScale(float vidResIndex, bool taau) {
  if(vidResIndex==0)
    return 1.f;
  if(vidResIndex==1)
    return taau ? 2.f/3.f : 0.75f;
  return 0.5f;
  }

float Taa::upscaleDepthOffset(const Matrix4x4& proj) {
  // depth = (m22*z + m32)/(m23*z + m33) of the view's z: at infinity m22/m23
  const float wz = proj.at(2,3);
  if(wz==0.f)
    return 0.f;
  return proj.at(2,2)/wz - 1.f;
  }

float Taa::upscaleHidden(float invWExpected, float invWStored, float tol) {
  const float nearer = invWStored/std::max(invWExpected, 1e-12f) - 1.f;
  return std::clamp((nearer - tol)/std::max(tol, 1e-6f), 0.f, 1.f);
  }

Matrix4x4 Taa::jitterMatrix(const Vec2& px, uint32_t w, uint32_t h) {
  auto m = Matrix4x4::mkIdentity();
  m.translate(2.f*px.x/float(std::max(w,1u)), 2.f*px.y/float(std::max(h,1u)), 0.f);
  return m;
  }

Matrix4x4 Taa::reprojection(const View& cur, const View& prev, const Matrix4x4& jitter) {
  const Mat j     = toMat(jitter);
  const Mat curVp = mul(j, mul(toMat(cur.proj), toMat(cur.viewLwc)));
  // a point relative to this camera, moved to be relative to the previous one
  const Mat shift = translation(double(cur.origin.x) - double(prev.origin.x),
                                double(cur.origin.y) - double(prev.origin.y),
                                double(cur.origin.z) - double(prev.origin.z));
  const Mat prvVp = mul(j, mul(toMat(prev.proj), toMat(prev.viewLwc)));
  return toMatrix(mul(prvVp, mul(shift, inverse(curVp))));
  }

Matrix4x4 Taa::viewProjectPrev(const View& prev, const Matrix4x4& jitter) {
  return toMatrix(mul(toMat(jitter), mul(toMat(prev.proj), toMat(prev.viewLwc))));
  }

Taa::MotionCamera Taa::motionCamera(const View& cur, const View& prev, bool continuous, const Matrix4x4& jitter) {
  MotionCamera ret;
  ret.reprojectClip   = continuous ? reprojection(cur, prev, jitter) : Matrix4x4::mkIdentity();
  ret.viewProjectPrev = viewProjectPrev(continuous ? prev : cur, jitter);
  return ret;
  }

Vec2 Taa::motionResidual(const Matrix4x4& reprojectClip, const Matrix4x4& viewProjectPrev, const Vec4& clipCur,
                         const Vec3& d) {
  // as the shaders do it: prevStatic and prevDelta are the varyings, the division is per fragment
  Vec4 prevStatic = clipCur;
  reprojectClip.project(prevStatic);
  Vec4 prevDelta = Vec4(d.x, d.y, d.z, 0);
  viewProjectPrev.project(prevDelta);
  const float w0 = prevStatic.w, w1 = prevStatic.w + prevDelta.w;
  if(w0<=0 || w1<=0)
    return Vec2();
  // ((s+d)/w1 - s/w0)*0.5 over one denominator, as main.frag: exactly 0 for d=0
  const float den = w0*w1;
  return Vec2((prevDelta.x*w0 - prevStatic.x*prevDelta.w)/den*0.5f,
              (prevDelta.y*w0 - prevStatic.y*prevDelta.w)/den*0.5f);
  }

Taa::ResolveWeights Taa::resolveWeights(float alpha, float lumCur, float lumHist, float mask, float maskPrev) {
  // as taa_resolve.frag
  const float k = std::max(mask, maskPrev);
  const float a = alpha*(1.f-k) + 1.f*k;
  ResolveWeights w;
  w.cur  = a      /(1.f + (1.f-k)*lumCur);
  w.hist = (1.f-a)/(1.f + (1.f-k)*lumHist);
  return w;
  }

float Taa::resolveBlend(const ResolveWeights& w, float cur, float hist) {
  return (cur*w.cur + hist*w.hist)/(w.cur + w.hist);
  }

float Taa::rotationAngle(const Matrix4x4& a, const Matrix4x4& b) {
  // trace(Ra^T Rb) = 1 + 2 cos(angle); a sign flip of both (the view's scale -1) cancels out
  double tr = 0, na = 0, nb = 0;
  for(int c=0; c<3; ++c) {
    for(int i=0; i<3; ++i) {
      tr += double(a.at(c,i))*double(b.at(c,i));
      na += double(a.at(c,i))*double(a.at(c,i));
      nb += double(b.at(c,i))*double(b.at(c,i));
      }
    }
  if(na<=0 || nb<=0)
    return 0;
  // rows of a rotation are unit: the norms are 3 each; scale them away should the view carry a scale
  tr *= 3.0/std::sqrt(na*nb);
  const double c = std::clamp((tr-1.0)*0.5, -1.0, 1.0);
  return float(std::acos(c)*180.0/M_PI);
  }

bool Taa::isCameraJump(const View& cur, const View& prev) {
  const Vec3 d = cur.origin - prev.origin;
  if(d.length()>JumpDistance)
    return true;
  return rotationAngle(cur.viewLwc, prev.viewLwc)>JumpAngle;
  }
