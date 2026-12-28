#pragma once

#include "clusterlod.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace ClusterVoxels {

// Offline reference for closed foliage. Measure the union of projected triangles,
// including overlap between different shoots, independently of the voxel lattice.
class FoliageProjection {
  using Point = ClusterLod::Point;
  static constexpr int Size = 2048;
  struct Pixel {
    float low  =  std::numeric_limits<float>::infinity();
    float high = -std::numeric_limits<float>::infinity();
    float back = 0;
    float front = 0;
    };
  struct View {
    std::vector<Pixel> pixels;
    double pitch = 0;
    };
  std::array<View,3> views;
  Point lo = {INFINITY, INFINITY, INFINITY};
  Point hi = {-INFINITY, -INFINITY, -INFINITY};

  public:
    struct Reference {
      std::array<double,3> area = {}, box = {};
      std::array<double,6> tone = {};
      };

    void include(const Point& p) {
      for(size_t i=0; i<3; ++i) {
        if(!std::isfinite(p[i]))
          throw std::invalid_argument("Non-finite foliage position");
        lo[i] = std::min(lo[i],p[i]);
        hi[i] = std::max(hi[i],p[i]);
        }
      }

    void prepare() {
      for(size_t d=0; d<3; ++d) {
        const auto x = (d+1)%3, y = (d+2)%3;
        auto& v = views[d];
        v.pitch = std::max(hi[x]-lo[x],hi[y]-lo[y])/double(Size);
        if(!(v.pitch>0 && std::isfinite(v.pitch)))
          throw std::invalid_argument("Degenerate closed foliage bounds");
        v.pixels.resize(Size*Size);
        }
      }

    // Solid needles and twigs have one palette sample per face.
    void add(const Point& a, const Point& b, const Point& c, float luma) {
      for(size_t d=0; d<3; ++d) {
        const auto x = (d+1)%3, y = (d+2)%3;
        auto& v = views[d];
        const auto at = [&](float p, size_t axis) { return (double(p)-lo[axis])/v.pitch-0.5; };
        const int x0 = std::max(0,int(std::ceil(at(std::min({a[x],b[x],c[x]}),x))));
        const int x1 = std::min(Size-1,int(std::floor(at(std::max({a[x],b[x],c[x]}),x))));
        if(x0>x1)
          continue;
        const int y0 = std::max(0,int(std::ceil(at(std::min({a[y],b[y],c[y]}),y))));
        const int y1 = std::min(Size-1,int(std::floor(at(std::max({a[y],b[y],c[y]}),y))));
        if(y0>y1)
          continue;
        const double bx = b[x]-a[x], by = b[y]-a[y], cx = c[x]-a[x], cy = c[y]-a[y];
        const double det = bx*cy-by*cx;
        if(det==0)
          continue;
        for(int j=y0; j<=y1; ++j)
          for(int i=x0; i<=x1; ++i) {
            const double dx = lo[x]+(i+0.5)*v.pitch-a[x], dy = lo[y]+(j+0.5)*v.pitch-a[y];
            const double u = (dx*cy-dy*cx)/det, w = (dy*bx-dx*by)/det;
            if(u<0 || w<0 || u+w>1)
              continue;
            auto& p = v.pixels[size_t(j*Size+i)];
            const float z = float(a[d]+u*(b[d]-a[d])+w*(c[d]-a[d]));
            if(z<p.low) {
              p.low = z;
              p.back = luma;
              }
            if(z>p.high) {
              p.high = z;
              p.front = luma;
              }
            }
        }
      }

    // Fraction of a projected voxel face hit by the original geometry.
    double coverage(size_t d, int x, int y, const Point& origin, double edge) const {
      const auto& v = views[d];
      const auto lower = [&](size_t a, int i) {
        return std::clamp(int(std::ceil((origin[a]+double(i)*edge-lo[a])/v.pitch-0.5)),0,Size);
        };
      const auto u = (d+1)%3, w = (d+2)%3;
      const int x0 = lower(u,x), x1 = lower(u,x+1), y0 = lower(w,y), y1 = lower(w,y+1);
      double hits = 0;
      for(int j=y0; j<y1; ++j)
        for(int i=x0; i<x1; ++i) {
          const auto& p = v.pixels[size_t(j*Size+i)];
          hits += p.high>=p.low;
          }
      return std::min(1.,hits*v.pitch*v.pitch/(edge*edge));
      }

    Reference finish() const {
      Reference ref;
      for(size_t d=0; d<3; ++d) {
        auto& view = views[d];
        const auto x = (d+1)%3, y = (d+2)%3;
        ref.box[d] = double(hi[x]-lo[x])*(hi[y]-lo[y]);
        double count = 0;
        for(const auto& p : view.pixels) {
          if(p.high<p.low)
            continue;
          ++count;
          ref.tone[2*d]   += p.back;
          ref.tone[2*d+1] += p.front;
          }
        if(count==0)
          throw std::invalid_argument("Empty closed foliage projection");
        ref.area[d] = count*view.pitch*view.pitch;
        ref.tone[2*d]   /= count;
        ref.tone[2*d+1] /= count;
        }
      return ref;
      }
  };

}
