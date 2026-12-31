#pragma once

#include "probe.h"

#include "graphics/mesh/animmath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <stdexcept>

// Model-space error before IK. Keep the same affine multiplication and root
// centering as Pose::implMkSkeleton, with the shared logical motion omitted.
struct Quality {
  using Matrix = Tempest::Matrix4x4;

  struct Errors {
    std::vector<double> values;
    double worst = -1;
    std::string where;

    void add(double value, const Clip& clip, size_t i) {
      if(!std::isfinite(value))
        throw std::runtime_error("invalid pose error in " + clip.name);
      values.push_back(value);
      if(value>worst) {
        worst = value;
        where = clip.name + "/" + clip.bones[i];
        }
      }

    void report(const char* variant, const char* metric) const {
      if(values.empty())
        throw std::runtime_error(std::string("missing coverage for ") + metric);
      auto sorted = values;
      std::sort(sorted.begin(),sorted.end());
      auto percentile = [&](size_t p) { return sorted[(p*sorted.size()-1)/100]; };
      std::printf("quality %s %s n=%zu p50=%.9g p95=%.9g p99=%.9g max=%.9g at=%s\n",
                  variant,metric,sorted.size(),percentile(50),percentile(95),percentile(99),worst,where.c_str());
      }
    };

  Errors position,rotation,foot,hand,weapon,loopPosition,loopRotation;

  static std::vector<Matrix> hierarchy(const Clip& clip, const Sample* samples) {
    if(clip.count()==0 || clip.parent.size()!=clip.count() || !samples)
      throw std::runtime_error("invalid hierarchy in " + clip.name);
    auto origin = Matrix::mkIdentity();
    std::vector<Matrix> result(clip.count());
    for(size_t i=0;i<clip.count();++i) {
      const int p = clip.parent[i];
      if(p < -1 || p>=int(i))
        throw std::runtime_error("expected parent-first hierarchy in " + clip.name);
      mulSampleDirect(result[i],p<0 ? origin : result[p],samples[i]);
      }
    return result;
    }

  static double distance(const Matrix& a, const Matrix& b, double x=0) {
    double sum = 0;
    for(size_t j=0;j<3;++j) {
      const double d = (double(a[3][j])-b[3][j]) + x*(double(a[0][j])-b[0][j]);
      sum += d*d;
      }
    return std::sqrt(sum);
    }

  // ||R1-R2||_F = sqrt(8) sin(angle/2). Unlike acos(trace), this resolves
  // small differences even for nearly identical float matrices.
  static double angle(const Matrix& a, const Matrix& b) {
    double sum = 0;
    for(size_t i=0;i<3;++i) {
      const double na = std::hypot(double(a[i][0]),double(a[i][1]),double(a[i][2]));
      const double nb = std::hypot(double(b[i][0]),double(b[i][1]),double(b[i][2]));
      if(!(na>0 && nb>0))
        throw std::runtime_error("invalid bone rotation");
      for(size_t j=0;j<3;++j) {
        const double d = a[i][j]/na - b[i][j]/nb;
        sum += d*d;
        }
      }
    return std::asin(std::min(std::sqrt(sum/8),1.0))*360/std::numbers::pi;
    }

  void add(const Clip& clip, const Sample* reference, const Sample* candidate, bool seam) {
    const auto a = hierarchy(clip,reference);
    const auto b = hierarchy(clip,candidate);
    size_t socket = clip.count(), wrist = clip.count();
    for(size_t i=0;i<clip.count();++i) {
      const double cm = distance(a[i],b[i]);
      const double deg = angle(a[i],b[i]);
      position.add(cm,clip,i);
      rotation.add(deg,clip,i);
      if(seam) {
        loopPosition.add(cm,clip,i);
        loopRotation.add(deg,clip,i);
        }
      auto name = clip.bones[i];
      for(char& c:name) {
        if(c>='a' && c<='z') c -= 'a'-'A';
        if(c==' ') c = '_';
        }
      // Include swing as well as support, so the maximum bounds planted feet.
      if(name.find("FOOT")!=std::string::npos)
        foot.add(cm,clip,i);
      if(name=="ZS_RIGHTHAND" || name=="WEAPON_R") {
        socket = i;
        } else if(!name.starts_with("ZS_") && name.find("HAND")!=std::string::npos) {
        hand.add(cm,clip,i);
        if(name=="BIP01_R_HAND" || name=="HAND_R" || name=="RIGHT_HAND")
          wrist = i;
        }
      }
    // Same local axis as the item-wake sword fixture. Use a wrist proxy for
    // rigs without a socket, and no blade metric for rigs without either.
    const size_t grip = socket<clip.count() ? socket : wrist;
    if(grip<clip.count())
      weapon.add(distance(a[grip],b[grip],-100),clip,grip);
    }

  void report(const char* variant) const {
    position.report(variant,"position_cm");
    rotation.report(variant,"rotation_deg");
    foot.report(variant,"foot_cm");
    hand.report(variant,"hand_cm");
    weapon.report(variant,"blade_cm");
    loopPosition.report(variant,"seam_cm");
    loopRotation.report(variant,"seam_deg");
    }
  };
