#include "graphics/displacement.h"
#include "graphics/mesh/clusterlod.h"
#include "graphics/mesh/clusterpages.h"
#define RT_PROXY_BLAS_NO_SETTINGS
#include "graphics/rtproxyblas.h"
#define CLUSTER_PAGE_POOL_CPU_ONLY
#include "graphics/clusterpagepool.h"

#undef meshopt_simplifyWithAbsoluteAttributes
#include "meshoptimizer.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <stdexcept>
#include <string>

namespace {

enum class SimplifierFault { None, MixedMaterialWedge, OpenBoundary };
SimplifierFault simplifierFault = SimplifierFault::None;

}

// The test target routes the builder's simplifier call here. Every other call
// uses the real simplifier result unchanged.
extern "C" size_t clusterLodTestSimplifyWithAbsoluteAttributes(
    unsigned int* destination, const unsigned int* indices, size_t indexCount,
    const float* positions, size_t vertexCount, size_t positionStride,
    const float* attributes, size_t attributeStride, const float* weights, size_t attributeCount,
    const unsigned char* locks, const unsigned int* tags, size_t targetIndexCount,
    unsigned int options, float* resultError, float* positionError) {
  const auto count = meshopt_simplifyWithAbsoluteAttributes(destination,indices,indexCount,
                        positions,vertexCount,positionStride,attributes,attributeStride,weights,attributeCount,
                        locks,tags,targetIndexCount,options,resultError,positionError);
  if(simplifierFault==SimplifierFault::OpenBoundary && count>=6 && count*100<=indexCount*85) {
    simplifierFault = SimplifierFault::None;
    return count-3;
    }
  if(simplifierFault!=SimplifierFault::MixedMaterialWedge || !tags || count*100>indexCount*85)
    return count;

  const auto position = [&](unsigned int vertex) {
    const auto bytes = reinterpret_cast<const char*>(positions) + size_t(vertex)*positionStride;
    return std::span(reinterpret_cast<const float*>(bytes),3);
    };
  const auto simplified = std::span(destination,count);
  for(size_t i=0; i<count; ++i) {
    const auto wedge = simplified[i];
    // Keep the triangle's leading material, position topology and both
    // materials' sets of surviving positions unchanged.
    if(i%3==0 || std::ranges::count(simplified,wedge)<2)
      continue;
    for(const auto other : simplified) {
      if(tags[wedge]!=tags[other] && std::ranges::equal(position(wedge),position(other))) {
        simplified[i] = other;
        simplifierFault = SimplifierFault::None;
        return count;
        }
      }
    }
  return count;
  }

namespace {

using namespace ClusterLod;

constexpr float Infinity = std::numeric_limits<float>::infinity();
constexpr uint32_t GridSize = 40;
constexpr float CellCm = 160.f;
constexpr std::array<uint32_t, 4> MaterialCuts = {0,13,27,GridSize};
constexpr std::array<uint32_t, 5> ChartCuts = {0,10,20,30,GridSize};
constexpr float MaterialBendZ = 2400.f;

enum class Model { Flat, Hill, Seams, Overhang, FinishedBranch };

struct Fixture {
  Model                 model;
  std::vector<Vertex>   vertices;
  std::vector<Triangle> triangles;
  std::vector<uint8_t>  boundary;
  Point                 contact{};
  };

void require(bool condition, const char* message) {
  if(!condition)
    throw std::runtime_error(message);
  }

Vertex groundVertex(Model model, float x, float z, size_t chart) {
  float y = 0.f;
  if(model==Model::Hill) {
    const float dx = (x-2100.f)/2050.f, dz = (z-3800.f)/1800.f;
    const float hill = std::max(0.f,1.f-dx*dx-dz*dz);
    y = 1000.f*hill*hill + 28.f*hill*std::sin(x*0.025f)*std::sin(z*0.026f);
    }
  return {{x,y,z}, chart>=3 ? Point{0.f,0.8f,0.6f} : Point{0.f,1.f,0.f},
          {x/6400.f,z/6400.f+(chart>=2 ? 7.f : 0.f)}, chart>=1 ? 0xffe0c080u : 0xffffffffu};
  }

void addQuad(Fixture& mesh, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t material) {
  mesh.triangles.push_back({{a,b,c},material});
  mesh.triangles.push_back({{a,c,d},material});
  }

float materialCut(size_t material, float z) {
  const float bend = std::abs(z-MaterialBendZ)*0.125f;
  const float raster = std::abs(std::remainder(z,2.f*CellCm))*0.25f;
  const float x = float(MaterialCuts[material])*CellCm;
  if(material==1)
    return x+bend+raster;
  if(material==2)
    return x-bend-raster;
  return x;
  }

void addGround(Fixture& mesh, uint32_t x0, uint32_t x1, uint32_t z0, uint32_t z1, uint32_t material, size_t chart) {
  const auto start = uint32_t(mesh.vertices.size()), stride = x1-x0+1;
  for(uint32_t z=z0; z<=z1; ++z)
    for(uint32_t x=x0; x<=x1; ++x) {
      const float pz = float(z)*CellCm;
      float px = float(x)*CellCm;
      if(mesh.model==Model::Seams) {
        const float left = materialCut(material,pz), right = materialCut(material+1,pz);
        px = x==x1 ? right : left+(right-left)*float(x-x0)/float(x1-x0);
        }
      mesh.vertices.push_back(groundVertex(mesh.model,px,pz,chart));
      // The caller can freeze an interior vertex even when it is not on an open edge.
      mesh.boundary.push_back(uint8_t(mesh.model==Model::Flat && x==GridSize/2));
      }
  for(uint32_t z=z0; z<z1; ++z)
    for(uint32_t x=x0; x<x1; ++x) {
      const uint32_t a = start+(z-z0)*stride+(x-x0);
      addQuad(mesh,a,a+stride,a+stride+1,a+1,material);
      }
  }

Fixture makeFixture(Model model) {
  Fixture mesh{model,{},{},{}};
  if(model==Model::Seams) {
    for(size_t m=0; m+1<MaterialCuts.size(); ++m)
      for(size_t chart=0; chart+1<ChartCuts.size(); ++chart)
        addGround(mesh,MaterialCuts[m],MaterialCuts[m+1],ChartCuts[chart],ChartCuts[chart+1],uint32_t(m),chart);
    }
  else if(model==Model::Overhang) {
    // An extruded rock with a re-entrant cross-section and a downward-facing underside.
    constexpr std::array<std::array<float, 2>, 8> profile =
        {{{0,0},{0,1800},{1200,2900},{1200,4300},{2000,4900},{3000,4200},{2600,1800},{900,0}}};
    constexpr uint32_t Steps = 5;
    for(size_t f=0; f<profile.size(); ++f) {
      const auto [y,z] = profile[f];
      const auto [yn,zn] = profile[(f+1)%profile.size()];
      const float dy = yn-y, dz = zn-z, length = std::hypot(dy,dz);
      const auto start = uint32_t(mesh.vertices.size());
      for(uint32_t s=0; s<=Steps; ++s)
        for(uint32_t x=0; x<=GridSize; ++x) {
          const float t = float(s)/float(Steps);
          mesh.vertices.push_back({{float(x)*CellCm,y+t*dy,z+t*dz},{0,-dz/length,dy/length},{float(x)/40.f,t},0xffffffffu});
          }
      for(uint32_t s=0; s<Steps; ++s)
        for(uint32_t x=0; x<GridSize; ++x) {
          const uint32_t a = start+s*(GridSize+1)+x;
          addQuad(mesh,a,a+1,a+GridSize+2,a+GridSize+1,0);
          }
      }
    mesh.boundary.resize(mesh.vertices.size());
    }
  else if(model==Model::FinishedBranch) {
    addGround(mesh,0,GridSize,0,GridSize,0,0);
    constexpr uint32_t ContactX = 24, ContactZ = 21, PatchRadius = 14;
    mesh.vertices[ContactZ*(GridSize+1)+ContactX].position[1] = 16.f;
    const Point point = mesh.vertices[ContactZ*(GridSize+1)+ContactX].position;
    mesh.contact = point;

    // This frozen sheet stops while the ground continues to simplify. Its only
    // contact with the ground is interior to both sheets, away from any open edge.
    const auto start = uint32_t(mesh.vertices.size());
    constexpr uint32_t PatchWidth = PatchRadius*2+1;
    for(uint32_t z=0; z<PatchWidth; ++z)
      for(uint32_t x=0; x<PatchWidth; ++x) {
        const float dx = float(x)-float(PatchRadius), dz = float(z)-float(PatchRadius);
        const float y = std::hypot(dx,dz)*80.f;
        auto vertex = groundVertex(Model::Flat,point[0]+dx*68.f,point[2]+dz*68.f,0);
        vertex.position[1] = point[1]+y;
        mesh.vertices.push_back(vertex);
        mesh.boundary.push_back(uint8_t(x!=PatchRadius || z!=PatchRadius));
        }
    for(uint32_t z=0; z+1<PatchWidth; ++z)
      for(uint32_t x=0; x+1<PatchWidth; ++x) {
        const uint32_t a = start+z*PatchWidth+x;
        addQuad(mesh,a,a+PatchWidth,a+PatchWidth+1,a+1,1);
        }
    }
  else {
    addGround(mesh,0,GridSize,0,GridSize,0,0);
    }
  return mesh;
  }

Point difference(const Point& a, const Point& b) {
  return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};
  }

float distance(const Point& a, const Point& b) {
  const auto d = difference(a,b);
  return std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
  }

float dot(const Point& a, const Point& b) {
  return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
  }

Point cross(const Point& a, const Point& b) {
  return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
  }

Point along(const Point& a, const Point& direction, float t) {
  return {a[0]+t*direction[0],a[1]+t*direction[1],a[2]+t*direction[2]};
  }

Point closestOnEdge(const Point& p, const Point& a, const Point& b) {
  const auto ab = difference(b,a);
  return along(a,ab,std::clamp(dot(difference(p,a),ab)/dot(ab,ab),0.f,1.f));
  }

Point closestOnTriangle(const Point& p, const std::array<Point,3>& triangle) {
  const auto& [a,b,c] = triangle;
  const auto ab = difference(b,a), bc = difference(c,b), ca = difference(a,c);
  const auto normal = cross(ab,bc);
  if(dot(cross(ab,difference(p,a)),normal)>=0.f && dot(cross(bc,difference(p,b)),normal)>=0.f &&
     dot(cross(ca,difference(p,c)),normal)>=0.f)
    return along(p,normal,-dot(difference(p,a),normal)/dot(normal,normal));
  const auto candidates = {closestOnEdge(p,a,b),closestOnEdge(p,b,c),closestOnEdge(p,c,a)};
  return *std::ranges::min_element(candidates,{},[&](const Point& q){ return distance(p,q); });
  }

using PositionBits = std::array<uint32_t, 3>;
using Edge = std::array<PositionBits, 2>;
using Segment = std::array<Point, 2>;

struct EdgeUse {
  std::array<uint32_t, 2> materials{NoGroup,NoGroup};
  double hillAreaFlux = 0.0;
  int balance = 0, count = 0;
  bool materialInterface() const { return count==2 && materials[0]!=materials[1]; }
  };

struct Face {
  std::array<Point, 3> vertices;
  Point min, max;
  uint32_t material;

  bool within(const Point& point, float radius) const {
    for(size_t k=0; k<3; ++k)
      if(point[k]<min[k]-radius || point[k]>max[k]+radius)
        return false;
    return true;
    }
  };

struct Surface {
  std::map<Edge, EdgeUse> edges;
  std::set<PositionBits>  vertices;
  std::vector<Face>      faces;
  std::array<double, 3>  area{};
  std::array<bool, 2>    touches{};
  double                hillHeightScale = 1.0;
  double                hillProjectedPerimeter = 0.0;
  double                hillBackfaceArea = 0.0;
  size_t                hillBackfaces = 0;
  bool                  hillHasVerticalFace = false;

  void add(const Fixture& fixture, const Vertex& a, const Vertex& b, const Vertex& c, uint32_t material) {
    const std::array<Vertex, 3> triangle = {a,b,c};
    const auto [nx,ny,nz] = cross(difference(b.position,a.position),difference(c.position,a.position));
    const double twiceArea = std::hypot(double(nx),double(ny),double(nz));
    const double faceArea = twiceArea*0.5;
    require(faceArea>0.0,"degenerate triangle in a cut");
    if(fixture.model==Model::Hill) {
      if(ny>0.f)
        hillHeightScale = std::max(hillHeightScale,twiceArea/double(ny));
      if(ny<0.f) {
        hillBackfaceArea -= double(ny)*0.5;
        ++hillBackfaces;
        }
      hillHasVerticalFace |= ny==0.f;
      }
    if(fixture.model==Model::Seams) {
      const float z = (a.position[2]+b.position[2]+c.position[2])/3.f;
      const size_t chart = size_t(z>=float(ChartCuts[1])*CellCm) + size_t(z>=float(ChartCuts[2])*CellCm)
                         + size_t(z>=float(ChartCuts[3])*CellCm);
      for(const auto& vertex : triangle) {
        const auto& p = vertex.position;
        require(p[2]>=float(ChartCuts[chart])*CellCm && p[2]<=float(ChartCuts[chart+1])*CellCm,
                "triangle crosses an attribute seam");
        const auto expected = groundVertex(fixture.model,p[0],p[2],chart);
        require(vertex.uv==expected.uv && vertex.normal==expected.normal && vertex.color==expected.color,
                "triangle lost UV, normal or color at a seam");
        }
      }
    else if(fixture.model==Model::FinishedBranch) {
      require(material<touches.size(),"wrong material on one of the touching sheets");
      for(const auto& vertex : triangle)
        touches[material] |= vertex.position==fixture.contact;
      }
    else {
      require(material==0,"wrong material on a single-material surface");
      if(fixture.model==Model::Overhang)
        require(a.normal==b.normal && b.normal==c.normal && ny*a.normal[1]+nz*a.normal[2]>0.f,
                "overhang face crossed a fold or lost its winding");
      }
    area.at(material) += faceArea;

    for(size_t i=0; i<3; ++i) {
      const size_t j = (i+1)%3;
      const auto from = std::bit_cast<PositionBits>(triangle[i].position);
      const auto to   = std::bit_cast<PositionBits>(triangle[j].position);
      vertices.insert(from);
      const bool forward = from<to;
      auto& use = edges[forward ? Edge{from,to} : Edge{to,from}];
      if(fixture.model==Model::Hill) {
        const auto delta = difference(triangle[j].position,triangle[i].position);
        use.hillAreaFlux += (double(nx)*delta[2]-double(nz)*delta[0])/twiceArea;
        hillProjectedPerimeter += std::hypot(double(delta[0]),double(delta[2]));
        }
      if(use.count<2)
        use.materials[size_t(use.count)] = material;
      ++use.count;
      use.balance += forward ? 1 : -1;
      }
    }

  double hillAreaVariation() const {
    double sum = 0.0;
    for(const auto& [edge,use] : edges)
      if(use.count==2)
        sum += std::abs(use.hillAreaFlux);
    return sum;
    }

  double hillInteriorLength() const {
    double sum = 0.0;
    for(const auto& [edge,use] : edges) {
      if(use.count!=2)
        continue;
      const auto delta = difference(std::bit_cast<Point>(edge[1]),std::bit_cast<Point>(edge[0]));
      sum += std::hypot(double(delta[0]),double(delta[2]));
      }
    return sum;
    }
  void addReferenceFace(const Vertex& a, const Vertex& b, const Vertex& c, uint32_t material) {
    Face face{{a.position,b.position,c.position},{},{},material};
    for(size_t k=0; k<3; ++k) {
      face.min[k] = std::min({a.position[k],b.position[k],c.position[k]});
      face.max[k] = std::max({a.position[k],b.position[k],c.position[k]});
      }
    faces.push_back(face);
    }
  };

struct Reference {
  struct Material {
    double contourLength = 0;
    size_t contourComponents = 0;
    };
  std::array<Material,3> materials;
  std::vector<Segment> interfaces;

  explicit Reference(const Surface& surface) {
    std::array<std::map<PositionBits,std::vector<PositionBits>>,3> contours;
    for(const auto& [edge,use] : surface.edges) {
      if(!use.materialInterface())
        continue;
      const auto [a,b] = edge;
      const Segment segment = {std::bit_cast<Point>(a),std::bit_cast<Point>(b)};
      interfaces.push_back(segment);
      const double length = distance(segment[0],segment[1]);
      for(uint32_t material : use.materials) {
        materials.at(material).contourLength += length;
        contours.at(material)[a].push_back(b);
        contours.at(material)[b].push_back(a);
        }
      }
    for(size_t m=0; m<contours.size(); ++m) {
      auto& contour = contours[m];
      while(!contour.empty()) {
        ++materials[m].contourComponents;
        std::vector<PositionBits> component = {contour.begin()->first};
        while(!component.empty()) {
          const auto position = component.back();
          component.pop_back();
          auto at = contour.find(position);
          if(at==contour.end())
            continue;
          component.insert(component.end(),at->second.begin(),at->second.end());
          contour.erase(at);
          }
        }
      }
    }

  float interfaceDistance(const Point& point) const {
    float best = Infinity;
    for(const auto& [a,b] : interfaces)
      best = std::min(best,distance(point,closestOnEdge(point,a,b)));
    return best;
    }

  void checkMaterial(const Surface& source, const Point& center, uint32_t material, float errorCm) const {
    constexpr float RoundoffCm = 0.005f;
    float best = Infinity;
    uint32_t nearestMaterial = NoGroup;
    Point nearest{};
    for(const auto& face : source.faces) {
      if(!face.within(center,best+RoundoffCm))
        continue;
      const auto point = closestOnTriangle(center,face.vertices);
      const float toCenter = distance(center,point);
      if(toCenter < best || (toCenter == best && material == face.material)) {
        best = toCenter;
        nearest = point;
        nearestMaterial = face.material;
        }
      }
    require(nearestMaterial!=NoGroup,"missing reference surface");
    require(nearestMaterial==material || interfaceDistance(nearest)<=errorCm+RoundoffCm,
            "triangle material disagrees with level zero outside the transition error band");
    }
  };

void checkJunctions(const Surface& surface) {
  std::set<Point> points;
  for(const auto& [edge,use] : surface.edges) {
    points.insert(std::bit_cast<Point>(edge[0]));
    points.insert(std::bit_cast<Point>(edge[1]));
    }
  for(const auto& [edge,use] : surface.edges) {
    const auto a = std::bit_cast<Point>(edge[0]), b = std::bit_cast<Point>(edge[1]);
    const std::array<double,3> d = {double(b[0])-a[0],double(b[1])-a[1],double(b[2])-a[2]};
    for(auto it=points.lower_bound({std::min(a[0],b[0]),-Infinity,-Infinity});
        it!=points.end() && (*it)[0]<=std::max(a[0],b[0]); ++it) {
      const auto& p = *it;
      if(p==a || p==b || p[1]<std::min(a[1],b[1]) || p[1]>std::max(a[1],b[1]) ||
         p[2]<std::min(a[2],b[2]) || p[2]>std::max(a[2],b[2]))
        continue;
      const std::array<double,3> v = {double(p[0])-a[0],double(p[1])-a[1],double(p[2])-a[2]};
      require(d[0]*v[1]!=d[1]*v[0] || d[1]*v[2]!=d[2]*v[1] || d[2]*v[0]!=d[0]*v[2],"T-junction in a cut");
      }
    }
  }

bool checkSurface(const Fixture& fixture, const Surface& source, const Reference& reference,
                  const std::set<PositionBits>& frozen, const Graph& graph, const std::vector<uint32_t>& cut,
                  std::vector<bool>& checkedLocation) {
  Surface surface;
  double cutError = 0;
  for(const auto id : cut) {
    const auto& cluster = graph.clusters.at(id);
    const float errorCm = cluster.refinedGroup==NoGroup ? 0.f : graph.groups[cluster.refinedGroup].errorCm;
    cutError = std::max(cutError,double(errorCm));
    for(size_t i=0; i<cluster.triangleCount; ++i) {
      const auto vertex = [&](size_t corner) -> const Vertex& {
        const auto local = graph.indices.at(cluster.indexOffset+i*3+corner);
        require(local<cluster.vertexCount,"index exceeds its meshlet");
        return graph.vertices.at(graph.vertexIndices.at(cluster.vertexOffset+local));
        };
      const auto& a = vertex(0);
      const auto& b = vertex(1);
      const auto& c = vertex(2);
      if(fixture.model==Model::Seams && !checkedLocation[id]) {
        const Point center = {(a.position[0]+b.position[0]+c.position[0])/3.f,
                              (a.position[1]+b.position[1]+c.position[1])/3.f,
                              (a.position[2]+b.position[2]+c.position[2])/3.f};
        reference.checkMaterial(source,center,cluster.material,errorCm);
        }
      surface.add(fixture,a,b,c,cluster.material);
      }
    checkedLocation[id] = true;
    }
  if(fixture.model==Model::FinishedBranch)
    require(surface.touches[0] && surface.touches[1],"a replacement detached the earlier finished branch");
  bool movedInterface = false;
  for(const auto& [edge,use] : surface.edges) {
    require(use.count==1 || (use.count==2 && use.balance==0),"unpaired interior edge or overlapping triangles");
    if(use.count==1) {
      const auto original = source.edges.find(edge);
      require(original!=source.edges.end() && original->second.count==1 && original->second.balance==use.balance,
              "open edge changed or crack appeared in a cut");
      }
    if(fixture.model==Model::Seams && use.materialInterface()) {
      const auto a = std::bit_cast<Point>(edge[0]), b = std::bit_cast<Point>(edge[1]);
      const float shift = reference.interfaceDistance(along(a,difference(b,a),0.5f));
      require(shift<=cutError+0.005,"the material interface moved beyond the transition error");
      movedInterface |= shift>0.005f;
      }
    }
  for(const auto& [edge,use] : source.edges) {
    if(use.count==1) {
      const auto at = surface.edges.find(edge);
      require(at!=surface.edges.end() && at->second.count==1,"open edge disappeared in a cut");
      }
    }
  for(const auto& point : frozen)
    require(surface.vertices.contains(point),"frozen vertex changed or disappeared in a cut");

  double hillTolerance = 0.0;
  if(fixture.model==Model::Hill) {
    require(!source.hillHasVerticalFace && source.hillBackfaces==0,"the reference hill must be an upward height field");
    const double heightError = cutError*source.hillHeightScale;
    if(surface.hillHasVerticalFace || surface.hillBackfaces!=0) {
      // Project vertically onto L0. Negative crossings add a pair of sheets.
      const double crossings = 1.0 + 2.0*double(surface.hillBackfaces);
      const double perimeter = surface.hillProjectedPerimeter + 2.0*crossings*source.hillInteriorLength();
      hillTolerance = heightError*perimeter + 2.0*source.hillHeightScale*surface.hillBackfaceArea;
      }
    else {
      // Convexity bounds the area change by the first variation on the larger surface.
      const auto& larger = source.area[0]>=surface.area[0] ? source : surface;
      hillTolerance = heightError*larger.hillAreaVariation();
      }
    }
  for(size_t m=0; m<source.area.size(); ++m) {
    const auto [length,components] = reference.materials[m];
    const double tubeArea = 2*cutError*length + std::numbers::pi*cutError*cutError*double(components);
    const double roundoff = source.area[m]*16*std::numeric_limits<float>::epsilon();
    double tolerance = source.area[m]*0.005;
    if(fixture.model==Model::Seams)
      tolerance = tubeArea + roundoff;
    if(fixture.model==Model::Hill)
      tolerance = hillTolerance + roundoff;
    require(std::abs(surface.area[m]-source.area[m])<=tolerance,"material area changed beyond tolerance");
    }
  checkJunctions(surface);
  return movedInterface;
  }

template<class T>
bool identicalBytes(const std::vector<T>& a, const std::vector<T>& b) {
  return a.size()==b.size() && (a.empty() || std::memcmp(a.data(),b.data(),a.size()*sizeof(T))==0);
  }

size_t checkFixture(Model model) {
  const auto fixture = makeFixture(model);
  const auto graph = build(fixture.vertices,fixture.triangles,fixture.boundary);
  const auto repeat = build(fixture.vertices,fixture.triangles,fixture.boundary);
  require(identicalBytes(graph.vertices,repeat.vertices) && identicalBytes(graph.vertexIndices,repeat.vertexIndices) &&
          identicalBytes(graph.indices,repeat.indices) && identicalBytes(graph.clusters,repeat.clusters) &&
          identicalBytes(graph.groups,repeat.groups),"graph payload is not byte-deterministic");

  Surface source;
  std::set<PositionBits> frozen;
  for(size_t i=0; i<fixture.vertices.size(); ++i)
    if(fixture.boundary[i])
      frozen.insert(std::bit_cast<PositionBits>(fixture.vertices[i].position));
  for(const auto& triangle : fixture.triangles) {
    const auto& v = triangle.vertices;
    source.add(fixture,fixture.vertices[v[0]],fixture.vertices[v[1]],fixture.vertices[v[2]],triangle.material);
    if(model==Model::Seams)
      source.addReferenceFace(fixture.vertices[v[0]],fixture.vertices[v[1]],fixture.vertices[v[2]],triangle.material);
    }
  const Reference reference(source);

  const View view{{-2000.f,1400.f,850.f},1080.f,1.6f};
  std::vector<uint32_t> leaves, tops;
  struct GroupTriangles { size_t input = 0, output = 0; };
  std::vector<GroupTriangles> groupTriangles(graph.groups.size());
  size_t leafTriangles = 0, topTriangles = 0;
  uint32_t maxLevel = 0;
  for(uint32_t id=0; id<graph.clusters.size(); ++id) {
    const auto& cluster = graph.clusters[id];
    require(cluster.vertexCount>0 && cluster.vertexCount<=MaxVertices &&
            cluster.triangleCount>0 && cluster.triangleCount<=MaxTriangles,"meshlet exceeds the 64/64 range");
    maxLevel = std::max(maxLevel,cluster.level);
    const auto& parent = graph.groups.at(cluster.parentGroup);
    const Group own = cluster.refinedGroup==NoGroup ? Group{cluster.bounds,0.f} : graph.groups.at(cluster.refinedGroup);
    groupTriangles[cluster.parentGroup].input += cluster.triangleCount;
    if(cluster.refinedGroup!=NoGroup)
      groupTriangles[cluster.refinedGroup].output += cluster.triangleCount;
    require((cluster.level==0)==(cluster.refinedGroup==NoGroup),"unexpected transition for meshlet level");
    require(std::isfinite(own.errorCm) && own.errorCm>=0.f && own.errorCm<=parent.errorCm,
            "parent error failed to include the maximum child error");
    require(distance(own.bounds.center,parent.bounds.center)+own.bounds.radius<=parent.bounds.radius+0.01f,
            "parent sphere does not contain its child's LOD sphere");
    for(size_t i=0; i<cluster.vertexCount; ++i) {
      const auto& p = graph.vertices.at(graph.vertexIndices.at(cluster.vertexOffset+i)).position;
      require(distance(p,cluster.bounds.center)<=cluster.bounds.radius+0.01f,"meshlet sphere misses a vertex");
      }
    if(cluster.level==0) {
      leaves.push_back(id);
      leafTriangles += cluster.triangleCount;
      }
    if(parent.errorCm==Infinity) {
      tops.push_back(id);
      topTriangles += cluster.triangleCount;
      }
    }
  for(size_t id=0; id<graph.groups.size(); ++id) {
    const auto [input,output] = groupTriangles[id];
    if(graph.groups[id].errorCm==Infinity)
      require(output==0,"terminal group produced a replacement");
    else if(output==0 || output*100>input*85)
      throw std::runtime_error("group "+std::to_string(id)+" kept "+std::to_string(output)+"/"+
                               std::to_string(input)+" input triangles, expected a nonempty replacement at most 85%");
    }
  require(leafTriangles==fixture.triangles.size() && topTriangles<leafTriangles,"fixture hierarchy did not simplify");
  if(model==Model::Seams && topTriangles*4>leafTriangles)
    throw std::runtime_error("seam-heavy fixture kept "+std::to_string(topTriangles)+"/"+
                             std::to_string(leafTriangles)+" input triangles at the top, expected at most 25%");
  require(selectCut(graph,view,0.f)==leaves,"zero threshold must select exactly level zero");
  require(selectCut(graph,view,Infinity)==tops,"infinite threshold must select exactly the branch tops");
  for(const View degenerate : {View{view.camera,0.f,view.verticalProjection},
                               View{view.camera,-view.viewportHeight,view.verticalProjection},
                               View{view.camera,view.viewportHeight,0.f}})
    for(const float threshold : {1.f,8.f,Infinity})
      require(selectCut(graph,degenerate,threshold)==leaves,
              "degenerate viewport height or projection must fall back to level zero");
  const View flipped{view.camera,view.viewportHeight,-view.verticalProjection};
  for(const float threshold : {0.5f,1.f,4.f,8.f})
    require(selectCut(graph,flipped,threshold)==selectCut(graph,view,threshold),
            "negative vertical projection must match its positive magnitude");
  if(model==Model::FinishedBranch)
    require(std::ranges::any_of(tops,[&](uint32_t id){
      const auto& cluster = graph.clusters[id];
      return cluster.material==1 && cluster.level+1<maxLevel;
      }),"touching branch did not stop early enough to exercise later replacements");

  std::vector<bool> checkedLocation(graph.clusters.size());
  bool movedInterface = false;

  // A whole level keeps the tops of any branches that ended in earlier rounds.
  for(uint32_t level=0; level<=maxLevel; ++level) {
    std::vector<uint32_t> cut;
    for(uint32_t id=0; id<graph.clusters.size(); ++id) {
      const auto& cluster = graph.clusters[id];
      if(cluster.level==level || (cluster.level<level && graph.groups[cluster.parentGroup].errorCm==Infinity))
        cut.push_back(id);
      }
    try {
      movedInterface |= checkSurface(fixture,source,reference,frozen,graph,cut,checkedLocation);
      }
    catch(const std::exception& error) {
      throw std::runtime_error("level "+std::to_string(level)+": "+error.what());
      }
    }

  std::mt19937 random(20261118);
  std::uniform_real_distribution<float> coordinate(-3600.f,10000.f);
  size_t mixedCuts = 0;
  for(size_t i=0; i<24; ++i) {
    const View sample{{coordinate(random),coordinate(random),coordinate(random)},1080.f,1.6f};
    std::vector<float> errors, thresholds;
    for(const auto& group : graph.groups) {
      const float projected = projectError(group,sample);
      errors.push_back(projected);
      if(std::isfinite(projected) && projected>0.f)
        thresholds.push_back(projected);
      }
    std::sort(thresholds.begin(),thresholds.end());
    const float threshold = thresholds.empty() ? 1.f : thresholds[i%thresholds.size()];
    std::vector<uint32_t> expected;
    for(uint32_t id=0; id<graph.clusters.size(); ++id) {
      const auto& cluster = graph.clusters[id];
      const float own = cluster.refinedGroup==NoGroup ? 0.f : errors[cluster.refinedGroup];
      const float parent = errors[cluster.parentGroup];
      require(own<=parent+0.0001f*std::max(1.f,own),"projected error is not monotone");
      if(own<=threshold && parent>threshold)
        expected.push_back(id);
      }
    const auto cut = selectCut(graph,sample,threshold);
    require(cut==expected && !cut.empty(),"finite threshold did not select the projected error interval");
    const auto level = graph.clusters[cut.front()].level;
    if(cut!=tops && std::ranges::any_of(cut,[&](uint32_t id){ return graph.clusters[id].level!=level; }))
      ++mixedCuts;
    try {
      movedInterface |= checkSurface(fixture,source,reference,frozen,graph,cut,checkedLocation);
      }
    catch(const std::exception& error) {
      const auto& p = sample.camera;
      throw std::runtime_error("camera "+std::to_string(i)+" ("+std::to_string(p[0])+", "+std::to_string(p[1])+", "+
                               std::to_string(p[2])+"), threshold "+std::to_string(threshold)+" px: "+error.what());
      }
    }
  if(model==Model::Seams)
    require(movedInterface,"the material interface stayed exact on every cut");
  std::cout << leafTriangles << " -> " << topTriangles << " triangles, " << maxLevel+1
            << " levels, " << mixedCuts << "/24 mixed camera cuts\n";
  return mixedCuts;
  }

void checkOpenBoundaryRejection() {
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,4,0,4,0,0);
  BuildStats stats;
  simplifierFault = SimplifierFault::OpenBoundary;
  buildWithStats(mesh.vertices,mesh.triangles,mesh.boundary,stats);
  require(simplifierFault==SimplifierFault::None,"the simplifier fault did not remove a triangle");
  require(stats.stoppedGroups[size_t(StopReason::Boundary)]==1,
          "the builder accepted a replacement with a changed open boundary");
  }

void checkLockedPositionRejection() {
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,3,0,3,0,0);
  const auto lockedVertex = uint32_t(mesh.vertices.size());
  // A small closed tetrahedron can disappear even when one vertex never moves.
  for(const auto& p : {Point{240,200,240},Point{280,200,240},Point{240,200,280},Point{240,240,240}})
    mesh.vertices.push_back({p,{0,1,0},{p[0]/6400.f,p[2]/6400.f},0xffffffffu});
  mesh.triangles.insert(mesh.triangles.end(),{
    {{lockedVertex,lockedVertex+1,lockedVertex+2},0}, {{lockedVertex,lockedVertex+2,lockedVertex+3},0},
    {{lockedVertex,lockedVertex+3,lockedVertex+1},0}, {{lockedVertex+1,lockedVertex+3,lockedVertex+2},0}});
  mesh.boundary.resize(mesh.vertices.size());
  mesh.boundary[lockedVertex] = 1;

  const auto graph = build(mesh.vertices,mesh.triangles,mesh.boundary);
  const auto cut = selectCut(graph,{{},1080.f,1.6f},Infinity);
  require(std::ranges::any_of(cut,[&](uint32_t id) {
    const auto& cluster = graph.clusters[id];
    const auto vertices = std::span(graph.vertexIndices).subspan(cluster.vertexOffset,cluster.vertexCount);
    return std::ranges::find(vertices,lockedVertex)!=vertices.end();
    }),"the builder lost a locked position while preserving the open edges");
  }

std::array<uint32_t,3> cutTriangle(const Graph& graph, const Cluster& cluster, uint32_t triangle) {
  std::array<uint32_t,3> ids;
  for(size_t corner=0; corner<ids.size(); ++corner) {
    const auto index = graph.indices[cluster.indexOffset+triangle*3+corner];
    ids[corner] = graph.vertexIndices[cluster.vertexOffset+index];
    }
  return ids;
  }

template<class Check>
void checkCoverageCuts(const Graph& graph, Check check) {
  constexpr View Views[] = {
    {{1200,1200,300},1080.f,1.6f},
    {{-600,850,2900},1440.f,1.496606f},
    {{2900,1800,-4500},720.f,2.414214f},
    };
  for(const auto& view : Views) {
    std::vector<float> thresholds = {0.f,1.f,8.f,Infinity};
    // The set changes only at a transition's projected error.
    for(const auto& group : graph.groups)
      if(std::isfinite(group.errorCm))
        thresholds.push_back(projectError(group,view));
    for(const float threshold : thresholds)
      check(view,threshold,selectCut(graph,view,threshold));
    }
  }

void checkFoldCoverage() {
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,4,0,4,0,0);
  const uint32_t first = uint32_t(mesh.vertices.size());
  // The needle is narrower than a millimetre across much of its length.
  // Its directed edges cancel, and area-weighted error can miss a metre-scale silhouette loss.
  constexpr Point Needle[] = {{290,1,310},{290.1f,1,310},{1800,1,310.1f},{290,1.1f,310}};
  for(const auto& p : Needle)
    mesh.vertices.push_back({p,{0,1,0},{p[0]/6400.f,p[2]/6400.f},0xffffffffu});
  const auto needleStart = mesh.triangles.size();
  mesh.triangles.insert(mesh.triangles.end(),{
    {{first,first+1,first+2},0},{{first,first+2,first+3},0},
    {{first+1,first+3,first+2},0},{{first,first+3,first+1},0}});
  mesh.boundary.resize(mesh.vertices.size());

  std::vector<Point> samples;
  for(const auto& triangle : std::span(mesh.triangles).subspan(needleStart)) {
    const auto [a,b,c] = triangle.vertices;
    const auto& p = mesh.vertices[a].position;
    const auto ab = difference(mesh.vertices[b].position,p);
    const auto ac = difference(mesh.vertices[c].position,p);
    for(int u=0; u<=4; ++u)
      for(int v=0; v<=4-u; ++v)
        samples.push_back(along(along(p,ab,float(u)*0.25f),ac,float(v)*0.25f));
    }

  const auto graph = build(mesh.vertices,mesh.triangles,mesh.boundary);
  require(std::ranges::any_of(graph.clusters,[](const Cluster& cluster) { return cluster.level>0; }),
          "the thin fold fixture did not exercise a finite replacement");
  checkCoverageCuts(graph,[&](const View& view, float threshold, const std::vector<uint32_t>& cut) {
    float cutErrorCm = 0.f, cutErrorPx = 0.f;
    std::vector<std::array<Point,3>> faces;
    for(const uint32_t id : cut) {
      const auto& cluster = graph.clusters[id];
      if(cluster.refinedGroup!=NoGroup) {
        const auto& own = graph.groups[cluster.refinedGroup];
        cutErrorCm = std::max(cutErrorCm,own.errorCm);
        cutErrorPx = std::max(cutErrorPx,projectError(own,view));
        }
      for(uint32_t t=0; t<cluster.triangleCount; ++t) {
        const auto [a,b,c] = cutTriangle(graph,cluster,t);
        faces.push_back({graph.vertices[a].position,graph.vertices[b].position,graph.vertices[c].position});
        }
      }
    for(const auto& p : samples) {
      float loss = Infinity;
      for(const auto& face : faces)
        loss = std::min(loss,distance(p,closestOnTriangle(p,face)));
      if(loss>cutErrorCm+0.005f)
        throw std::runtime_error("the cut error underestimates a lost point on the thin fold: "+std::to_string(loss)+
                                 " cm versus "+std::to_string(cutErrorCm)+" cm");
      const float lossPx = projectError({{p,0.f},loss},view);
      require(lossPx<=std::min(threshold,cutErrorPx)+0.005f,
              "the thin fold loses more coverage than the projected cut error");
      }
    });
  }

void checkLockedCard() {
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,4,0,4,0,0);
  const uint32_t first = uint32_t(mesh.vertices.size());
  for(const auto& p : {Point{960,20,260},Point{960,300,260},Point{960,300,410},Point{960,20,410}})
    mesh.vertices.push_back({p,{1,0,0},{p[2]/6400.f,p[1]/6400.f},0xffffffffu});
  const std::multiset<std::array<uint32_t,3>> card = {
    {first,first+1,first+2},{first,first+2,first+3},
    {first,first+2,first+1},{first,first+3,first+2}};
  for(const auto& triangle : card)
    mesh.triangles.push_back({triangle,0,true});
  mesh.boundary.resize(mesh.vertices.size());

  const auto graph = build(mesh.vertices,mesh.triangles,mesh.boundary);
  require(std::ranges::any_of(graph.clusters,[](const Cluster& cluster) { return cluster.level>0; }),
          "the locked card stopped the separate patch from simplifying");
  checkCoverageCuts(graph,[&](const View&, float, const std::vector<uint32_t>& cut) {
    std::multiset<std::array<uint32_t,3>> visible;
    for(const uint32_t id : cut) {
      const auto& cluster = graph.clusters[id];
      for(uint32_t t=0; t<cluster.triangleCount; ++t) {
        auto triangle = cutTriangle(graph,cluster,t);
        if(std::ranges::none_of(triangle,[&](uint32_t v) { return v>=first; }))
          continue;
        require(cluster.level==0,"a locked card triangle was replaced above level zero");
        std::rotate(triangle.begin(),std::ranges::min_element(triangle),triangle.end());
        visible.insert(triangle);
        }
      }
    require(visible==card,"the cut lost or changed a face of the two-sided locked card");
    });
  }

void checkMixedMaterialWedge() {
  const auto mesh = makeFixture(Model::Seams);
  BuildStats stats;
  simplifierFault = SimplifierFault::MixedMaterialWedge;
  const auto graph = buildWithStats(mesh.vertices,mesh.triangles,mesh.boundary,stats);
  require(simplifierFault==SimplifierFault::None,"the simplifier fault did not inject a mixed-material wedge");
  require(stats.stoppedGroups[size_t(StopReason::Material)]>0,
          "the builder did not reject the mixed-material triangle");

  std::vector<uint32_t> materials(mesh.vertices.size());
  for(const auto& triangle : mesh.triangles)
    for(const auto vertex : triangle.vertices)
      materials[vertex] = triangle.material;
  for(const auto& cluster : graph.clusters)
    for(size_t i=0; i<cluster.vertexCount; ++i)
      require(materials[graph.vertexIndices[cluster.vertexOffset+i]]==cluster.material,
              "a mixed-material wedge reached the graph");
  }

void checkDisappearingMaterial() {
  constexpr uint32_t Grid = 4, IslandMaterial = 1;
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,Grid,0,Grid,0,0);
  for(uint32_t z=1; z<3; ++z)
    for(uint32_t x=1; x<3; ++x) {
      const size_t face = 2*(z*Grid+x);
      mesh.triangles[face].material = mesh.triangles[face+1].material = IslandMaterial;
      }

  const auto graph = build(mesh.vertices,mesh.triangles,mesh.boundary);
  const auto island = std::ranges::find_if(graph.clusters,[](const Cluster& c) { return c.material==IslandMaterial; });
  require(island!=graph.clusters.end() && island->level==0,"the source material island is missing");
  const auto transition = island->parentGroup;
  const float error = graph.groups.at(transition).errorCm;
  require(std::isfinite(error) && std::ranges::none_of(graph.clusters,[&](const Cluster& c) {
    return c.refinedGroup==transition && c.material==IslandMaterial;
    }),"the material island did not disappear in its first replacement");
  require(error>=4.f*CellCm,"the material island disappeared below half its contour perimeter");
  }

void checkAccumulatedContourDrift() {
  constexpr uint32_t Width = 4, Height = 6;
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,Width,0,Height,0,0);
  mesh.model = Model::Seams;
  // A parabolic seam flattens in successive replacements on an otherwise flat mesh.
  for(auto& vertex : mesh.vertices) {
    const auto [x,y,z] = vertex.position;
    const float t = z/(float(Height)*CellCm);
    const float blend = 1.f-std::abs(x/(2.f*CellCm)-1.f);
    vertex = groundVertex(mesh.model,x+blend*80.f*t*(1.f-t),z/4.f,0);
    }
  Surface source;
  for(size_t i=0; i<mesh.triangles.size(); ++i) {
    auto& triangle = mesh.triangles[i];
    triangle.material = uint32_t((i/2)%Width>=Width/2);
    const auto& v = triangle.vertices;
    const auto& a = mesh.vertices[v[0]];
    const auto& b = mesh.vertices[v[1]];
    const auto& c = mesh.vertices[v[2]];
    source.add(mesh,a,b,c,triangle.material);
    source.addReferenceFace(a,b,c,triangle.material);
    }
  const auto graph = build(mesh.vertices,mesh.triangles,mesh.boundary);
  const auto cut = selectCut(graph,{{},1080.f,1.6f},Infinity);
  require(std::ranges::any_of(cut,[&](uint32_t id) { return graph.clusters[id].level>=2; }),
          "the curved material seam did not simplify across two levels");
  std::vector<bool> checkedLocation(graph.clusters.size());
  checkSurface(mesh,source,Reference(source),{},graph,cut,checkedLocation);
  }

float attributeErrorWithDetachedFace(float x) {
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,2,0,2,0,0);
  mesh.vertices[4].uv[0] += 2.f;
  for(const auto& p : {Point{x,0,0},Point{x,0,CellCm},Point{x+CellCm,0,0}})
    mesh.vertices.push_back({p,{0,1,0},{0,0},0xffffffffu});
  mesh.triangles.push_back({{9,10,11},0});
  mesh.boundary.assign(mesh.vertices.size(),1);
  mesh.boundary[4] = 0;

  BuildStats stats;
  const auto graph = buildWithStats(mesh.vertices,mesh.triangles,mesh.boundary,stats);
  const float error = graph.groups.at(0).errorCm;
  // Positional quadrics include a small regularization penalty even on a plane.
  require(std::isfinite(error) && error>10.f*stats.positionErrorCm.at(0),
          "the planar UV fixture must be dominated by attribute error");
  return error;
  }

void checkFoliageDilation() {
  constexpr uint32_t Segments = 320, WindWeights = 0x10203040u;
  std::vector<Vertex> vertices = {{{0,0,0},{0,0,1},{0.5f,0.5f},WindWeights}};
  std::vector<Triangle> triangles;
  for(uint32_t i=0; i<Segments; ++i) {
    const float angle = 2.f*std::numbers::pi_v<float>*float(i)/float(Segments);
    const float x = std::cos(angle), y = std::sin(angle);
    vertices.push_back({{1000.f*x,1000.f*y,0},{0,0,1},{0.5f+0.5f*x,0.5f+0.5f*y},WindWeights});
    triangles.push_back({{0,i+1,(i+1)%Segments+1},0});
    }
  // A bark triangle pins the first spoke of the foliage in both the fine and coarse cuts.
  vertices.push_back({{1000,0,100},{0,1,0},{0,1},WindWeights});
  triangles.push_back({{0,1,Segments+1},1,true});
  std::vector<uint8_t> locks(vertices.size());
  std::vector<Skin> skin;
  for(size_t i=0; i<vertices.size(); ++i)
    skin.push_back({1,2,uint8_t(i % 256)});
  BuildStats stats;
  const auto graph = buildFoliage(vertices,triangles,locks,stats,true,skin);
  require(stats.dilationCm.size()==graph.groups.size() &&
          std::ranges::any_of(stats.dilationCm,[](float amount) { return amount>0; }),
          "free foliage borders did not expand");
  require(graph.vertices.size()>vertices.size(),"foliage dilation did not use separate vertices");
  require(graph.skin.size()==graph.vertices.size(),"a dilated vertex lost its skin");
  for(size_t i=0; i<vertices.size(); ++i)
    require(graph.vertices[i].position==vertices[i].position && graph.vertices[i].color==vertices[i].color &&
            graph.skin[i]==skin[i],
            "foliage dilation changed the input geometry");
  for(size_t i=vertices.size(); i<graph.vertices.size(); ++i) {
    const auto source = std::ranges::find(vertices,graph.vertices[i].uv,&Vertex::uv);
    require(source!=vertices.end() && graph.skin[i]==skin[size_t(source-vertices.begin())],
            "a dilated foliage vertex changed its joint weights");
    }

  for(const auto& cluster : graph.clusters) {
    require(cluster.triangleCount<=MaxFoliageTriangles && cluster.vertexCount<=MaxFoliageVertices,
            "foliage exceeds logical cluster limits");
    const auto check = [&](uint32_t transition) {
      const auto& group = graph.groups.at(transition);
      require(group.errorCm>=stats.dilationCm.at(transition),"transition error omits dilation");
      const double distance = std::hypot(double(group.bounds.center[0])-cluster.bounds.center[0],
                                         double(group.bounds.center[1])-cluster.bounds.center[1],
                                         double(group.bounds.center[2])-cluster.bounds.center[2]);
      require(distance+cluster.bounds.radius<=group.bounds.radius,"transition sphere misses a cluster");
      };
    check(cluster.parentGroup);
    if(cluster.refinedGroup != NoGroup) {
      check(cluster.refinedGroup);
      require(graph.groups[cluster.parentGroup].errorCm>=graph.groups[cluster.refinedGroup].errorCm,
              "foliage errors are not monotone");
      }
    }
  const auto coarse = selectCut(graph,{{},1080,1.6f},Infinity);
  size_t coarseTriangles = 0;
  std::set<uint32_t> contact;
  for(const auto id : coarse) {
    const auto& cluster = graph.clusters[id];
    if(cluster.material==1) {
      require(cluster.level==0 && cluster.triangleCount==1,"bark was simplified");
      continue;
      }
    coarseTriangles += cluster.triangleCount;
    for(const auto vertex : std::span(graph.vertexIndices).subspan(cluster.vertexOffset,cluster.vertexCount))
      contact.insert(vertex);
    }
  require(coarseTriangles<Segments && contact.contains(0) && contact.contains(1),
          "foliage cut lost the trunk attachment");
  }

struct CutTopology {
  std::set<PositionBits>                verts;
  std::map<Edge, std::pair<int, int>>   edges; // (count, balance)
  };

CutTopology extractCutTopology(const Graph& graph, const std::vector<uint32_t>& cut) {
  CutTopology out;
  const auto bits = [](const Point& p) {
    const auto f = [](float v) { return v==0.f ? 0u : std::bit_cast<uint32_t>(v); };
    return PositionBits{f(p[0]),f(p[1]),f(p[2])};
    };
  for(const uint32_t cid : cut) {
    const auto& cl = graph.clusters[cid];
    for(uint32_t t=0; t<cl.triangleCount; ++t) {
      const auto ids = cutTriangle(graph,cl,t);
      const std::array<PositionBits,3> p = {
        bits(graph.vertices[ids[0]].position),
        bits(graph.vertices[ids[1]].position),
        bits(graph.vertices[ids[2]].position),
        };
      for(const auto& v : p)
        out.verts.insert(v);
      for(size_t k=0; k<3; ++k) {
        const auto& a = p[k];
        const auto& b = p[(k+1)%3];
        if(a==b)
          continue;
        const bool fwd = a<b;
        auto& st = out.edges[fwd ? Edge{a,b} : Edge{b,a}];
        ++st.first;
        st.second += fwd ? 1 : -1;
        }
      }
    }
  return out;
  }

std::vector<std::vector<uint32_t>> allDistinctCuts(const Graph& graph) {
  std::vector<std::vector<uint32_t>> cuts;
  const auto addCut = [&](std::vector<uint32_t> cut) {
    if(std::ranges::find(cuts,cut)==cuts.end())
      cuts.push_back(std::move(cut));
    };
  uint32_t maxLevel = 0;
  for(const auto& cl : graph.clusters)
    maxLevel = std::max(maxLevel,cl.level);
  for(uint32_t level=0; level<=maxLevel; ++level) {
    std::vector<uint32_t> cut;
    for(uint32_t id=0; id<graph.clusters.size(); ++id) {
      const auto& cl = graph.clusters[id];
      if(cl.level==level || (cl.level<level && graph.groups[cl.parentGroup].errorCm==Infinity))
        cut.push_back(id);
      }
    addCut(std::move(cut));
    }
  constexpr View views[] = {
    {{-800.f,900.f,600.f},1080.f,1.6f},
    {{2400.f,1100.f,1800.f},1440.f,1.496606f},
    };
  for(const auto& view : views) {
    addCut(selectCut(graph,view,0.f));
    addCut(selectCut(graph,view,Infinity));
    for(const auto& group : graph.groups)
      if(std::isfinite(group.errorCm))
        addCut(selectCut(graph,view,projectError(group,view)));
    }
  return cuts;
  }

void checkDoubleSidedCrossChunkContact() {
  // Two chunks of a two-sided sheet (front + back on every triangle). Front and back cancel
  // net winding on every edge, so sheet-aware boundary detection must preserve the chunk seam.
  const auto makeHalf = [](uint32_t x0, uint32_t x1) {
    Fixture mesh{Model::Flat,{},{},{}};
    const uint32_t nx = x1-x0+1, nz = 7;
    for(uint32_t z=0; z<nz; ++z)
      for(uint32_t x=x0; x<=x1; ++x)
        mesh.vertices.push_back({{float(x)*CellCm,0.f,float(z)*CellCm},{0,1,0},{float(x)/6.f,float(z)/6.f},0xffffffffu});
    mesh.boundary.assign(mesh.vertices.size(),0);
    for(uint32_t z=0; z+1<nz; ++z)
      for(uint32_t x=0; x+1<nx; ++x) {
        const uint32_t a = z*nx+x, b = a+nx, c = a+nx+1, d = a+1;
        mesh.triangles.push_back({{a,b,c},0});
        mesh.triangles.push_back({{a,c,b},0});
        mesh.triangles.push_back({{a,c,d},0});
        mesh.triangles.push_back({{a,d,c},0});
        }
    return mesh;
    };
  const auto left = makeHalf(0,4), right = makeHalf(4,8);
  const auto graphL = build(left.vertices,left.triangles,left.boundary);
  const auto graphR = build(right.vertices,right.triangles,right.boundary);
  const auto cutsL = allDistinctCuts(graphL), cutsR = allDistinctCuts(graphR);
  require(cutsL.size()>=2 && cutsR.size()>=2,"two-sided sheet halves must still simplify their interiors");

  const auto l0L = extractCutTopology(graphL,cutsL.front());
  const auto l0R = extractCutTopology(graphR,cutsR.front());
  std::set<Edge> sharedEdges;
  for(const auto& [e,_] : l0L.edges)
    if(l0R.edges.contains(e))
      sharedEdges.insert(e);
  require(sharedEdges.size()==6,"two-sided fixture must share 6 seam edges");

  for(const auto& cutL : cutsL) {
    const auto topL = extractCutTopology(graphL,cutL);
    for(const auto& cutR : cutsR) {
      const auto topR = extractCutTopology(graphR,cutR);
      for(const auto& e : sharedEdges) {
        const auto itL = topL.edges.find(e), itR = topR.edges.find(e);
        require(itL!=topL.edges.end() && itL->second.first==2 && itL->second.second==0 &&
                itR!=topR.edges.end() && itR->second.first==2 && itR->second.second==0,
                "two-sided sheet lost or altered a shared chunk-border edge on a mixed cut");
        }
      }
    }
  }

void checkIntraChunkNonManifoldEdge() {
  // A 3-face non-manifold T-junction inside one chunk (cnt=3, w=+-1) must not collapse to cnt=1, w=+-1.
  Fixture mesh{Model::Flat,{},{},{}};
  addGround(mesh,0,8,0,8,0,0);
  const uint32_t stride = 9;
  const uint32_t v0 = 4*stride+3, v1 = 4*stride+4;
  const uint32_t finA = uint32_t(mesh.vertices.size());
  mesh.vertices.push_back({{mesh.vertices[v0].position[0],320.f,mesh.vertices[v0].position[2]},{0,0,1},{0,1},0xffffffffu});
  mesh.vertices.push_back({{mesh.vertices[v1].position[0],320.f,mesh.vertices[v1].position[2]},{0,0,1},{1,1},0xffffffffu});
  mesh.boundary.assign(mesh.vertices.size(),0);
  mesh.triangles.push_back({{v0,v1,finA},0});
  mesh.triangles.push_back({{v1,finA+1,finA},0});

  const auto graph = build(mesh.vertices,mesh.triangles,mesh.boundary);
  const auto cuts = allDistinctCuts(graph);
  require(cuts.size()>=2,"intra-chunk non-manifold fixture must still simplify");
  const auto bits = [](const Point& p) {
    const auto f = [](float v) { return v==0.f ? 0u : std::bit_cast<uint32_t>(v); };
    return PositionBits{f(p[0]),f(p[1]),f(p[2])};
    };
  const auto p0 = bits(mesh.vertices[v0].position), p1 = bits(mesh.vertices[v1].position);
  const Edge junction = p0<p1 ? Edge{p0,p1} : Edge{p1,p0};
  const auto l0 = extractCutTopology(graph,cuts.front());
  require(l0.edges.at(junction).first==3,"fixture must have a 3-face non-manifold edge");
  for(const auto& cut : cuts) {
    const auto top = extractCutTopology(graph,cut);
    const auto it = top.edges.find(junction);
    require(it!=top.edges.end() && it->second==l0.edges.at(junction),
            "intra-chunk 3-face non-manifold edge changed count or winding on a cut");
    }
  }

void checkTwoChunkNonManifoldContact() {
  // Chunk A: 8x8 manifold ground sheet.
  // Chunk B: a wall whose bottom open edge attaches to an INTERIOR edge of Chunk A (3-face cross-chunk T-junction),
  //          plus a separate fin whose tip touches an INTERIOR vertex of Chunk A (point contact).
  Fixture chunkA{Model::Flat,{},{},{}};
  addGround(chunkA,0,8,0,8,0,0);
  chunkA.boundary.assign(chunkA.vertices.size(),0);
  const uint32_t stride = 9;
  const uint32_t edgeV0 = 4*stride+3, edgeV1 = 4*stride+4; // interior manifold edge of Chunk A
  const uint32_t pointV = 2*stride+6;                      // interior vertex of Chunk A

  Fixture chunkB{Model::Flat,{},{},{}};
  // 5x5 wall in Chunk B whose bottom-center edge (edgeV0, edgeV1) attaches to Chunk A's interior edge.
  const Point a0 = chunkA.vertices[edgeV0].position;
  const Point a1 = chunkA.vertices[edgeV1].position;
  const float dx = a1[0]-a0[0];
  for(uint32_t y=0; y<=5; ++y)
    for(uint32_t s=0; s<=5; ++s) {
      const Point pos = {a0[0]+(float(s)-2.f)*dx, float(y)*CellCm, a0[2]};
      chunkB.vertices.push_back({pos,{0,0,1},{float(s)/5.f,float(y)/5.f},0xffffffffu});
      }
  for(uint32_t y=0; y<5; ++y)
    for(uint32_t s=0; s<5; ++s) {
      const uint32_t v = y*6+s;
      addQuad(chunkB,v,v+1,v+7,v+6,0);
      }
  // Point-contact fin touching pointV
  const Point pt = chunkA.vertices[pointV].position;
  const uint32_t tip = uint32_t(chunkB.vertices.size());
  chunkB.vertices.push_back({pt,{1,0,0},{0,0},0xffffffffu});
  chunkB.vertices.push_back({{pt[0],CellCm,pt[2]+CellCm},{1,0,0},{1,1},0xffffffffu});
  chunkB.vertices.push_back({{pt[0],CellCm,pt[2]-CellCm},{1,0,0},{0,1},0xffffffffu});
  chunkB.triangles.push_back({{tip,tip+1,tip+2},0});
  chunkB.boundary.assign(chunkB.vertices.size(),0);

  const auto bits = [](const Point& p) {
    const auto f = [](float v) { return v==0.f ? 0u : std::bit_cast<uint32_t>(v); };
    return PositionBits{f(p[0]),f(p[1]),f(p[2])};
    };
  const auto p0 = bits(a0), p1 = bits(a1), pTip = bits(pt);
  const Edge contactEdge = p0<p1 ? Edge{p0,p1} : Edge{p1,p0};

  // 1. Reproduce the failure without contact pins on Chunk A: simplification drops the interior contact.
  const auto unpinnedA = build(chunkA.vertices,chunkA.triangles,chunkA.boundary);
  const auto unpinnedTop = extractCutTopology(unpinnedA,selectCut(unpinnedA,{{},1080.f,1.6f},Infinity));
  require(!unpinnedTop.edges.contains(contactEdge) || !unpinnedTop.verts.contains(pTip),
          "synthetic two-chunk fixture did not reproduce the unpinned contact loss");

  // 2. Pin the interior cross-chunk contact edge and point on Chunk A; Chunk B needs no extra pins.
  auto pinnedBoundary = chunkA.boundary;
  pinnedBoundary[pointV] = 1;
  const std::array<ClusterLod::Edge,1> pinnedEdges = {{{edgeV0,edgeV1}}};
  const auto graphA = build(chunkA.vertices,chunkA.triangles,pinnedBoundary,pinnedEdges);
  const auto graphB = build(chunkB.vertices,chunkB.triangles,chunkB.boundary);
  const auto cutsA = allDistinctCuts(graphA), cutsB = allDistinctCuts(graphB);
  require(cutsA.size()>=2 && cutsB.size()>=2,"both chunks must simplify across multiple cuts");

  for(const auto& cutA : cutsA) {
    const auto topA = extractCutTopology(graphA,cutA);
    for(const auto& cutB : cutsB) {
      const auto topB = extractCutTopology(graphB,cutB);
      const auto itA = topA.edges.find(contactEdge), itB = topB.edges.find(contactEdge);
      require(itA!=topA.edges.end() && itA->second.first==2 && itA->second.second==0,
              "Chunk A lost or tore the pinned cross-chunk T-junction edge on a mixed cut");
      require(itB!=topB.edges.end() && itB->second.first==1 && std::abs(itB->second.second)==1,
              "Chunk B lost its open side of the cross-chunk T-junction edge on a mixed cut");
      require(topA.verts.contains(pTip) && topB.verts.contains(pTip),
              "mixed cut detached the cross-chunk single-vertex point contact");
      }
    }
  }

void checkProxyCut() {
  // 1. Switch semantics without Settings dependency.
  require(RtProxyBlas::enabledFromEnv(nullptr, nullptr, true), "default proxy BLAS must be enabled");
  require(!RtProxyBlas::enabledFromEnv(nullptr, nullptr, false), "INI=0 must disable proxy BLAS");
  require(!RtProxyBlas::enabledFromEnv("0", nullptr, true), "JIVAT_RT_PROXY_BLAS=0 must disable");
  require(RtProxyBlas::enabledFromEnv("1", "0", false), "explicit JIVAT_RT_PROXY_BLAS=1 must win over LOD_PX=0");
  require(!RtProxyBlas::enabledFromEnv(nullptr, "0", true), "JIVAT_CLUSTER_LOD_PX=0 must fall back to L0");
  require(RtProxyBlas::enabledFromEnv(nullptr, "1", true), "JIVAT_CLUSTER_LOD_PX=1 must keep proxy BLAS");

  // 2. Dense 64x64 hill (8192 tris): verify watertightness, >=5x reduction, determinism and blocked-group handling.
  Fixture dense{Model::Hill,{},{},{}};
  const uint32_t N = 64;
  const float cell = 100.f;
  for(uint32_t z=0; z<=N; ++z)
    for(uint32_t x=0; x<=N; ++x) {
      const float fx = float(x)*cell, fz = float(z)*cell;
      const float y = 120.f*std::sin(fx*0.0012f)*std::cos(fz*0.0012f) + 2.5f*std::sin(fx*0.01f)*std::sin(fz*0.01f);
      dense.vertices.push_back({{fx,y,fz},{0.f,1.f,0.f},{fx/6400.f,fz/6400.f},0xffffffffu});
      }
  dense.boundary.assign(dense.vertices.size(),0);
  for(uint32_t z=0; z<N; ++z)
    for(uint32_t x=0; x<N; ++x) {
      const uint32_t v0 = z*(N+1)+x;
      addQuad(dense,v0,v0+1,v0+N+2,v0+N+1,0);
      }

  const auto graph = build(dense.vertices,dense.triangles,dense.boundary);
  const auto budget = RtProxyBlas::defaultBudget();
  const auto cut1 = selectProxyCut(graph, budget);
  const auto cut2 = selectProxyCut(graph, budget);
  require(cut1.clusters==cut2.clusters && cut1.selectedErrorCm==cut2.selectedErrorCm,
          "selectProxyCut must be deterministic");
  require(cut1.l0Triangles==size_t(N)*N*2,"proxy L0 triangle count mismatch");
  require(cut1.proxyTriangles>0 && cut1.proxyTriangles*5<=cut1.l0Triangles,
          "proxy cut on dense hill must achieve >=5x triangle reduction");

  // Watertightness check: open boundary edges match L0 identically, zero internal cracks.
  std::vector<uint32_t> l0Clusters;
  for(uint32_t i=0; i<graph.clusters.size(); ++i)
    if(graph.clusters[i].level==0)
      l0Clusters.push_back(i);
  const auto topL0 = extractCutTopology(graph,l0Clusters);
  const auto topProxy = extractCutTopology(graph,cut1.clusters);
  for(const auto& [edge, state] : topProxy.edges) {
    if(state.first==2 && state.second==0)
      continue;
    const auto it = topL0.edges.find(edge);
    require(it!=topL0.edges.end() && it->second==state,
            "proxy cut introduced an internal crack or altered open boundary");
    }
  for(const auto& [edge, state] : topL0.edges) {
    if(state.first==2 && state.second==0)
      continue;
    const auto it = topProxy.edges.find(edge);
    require(it!=topProxy.edges.end() && it->second==state,
            "proxy cut dropped an L0 open boundary edge");
    }

  // Blocked groups check: blocking every parent group forces the cut back to exact L0.
  std::vector<uint8_t> allBlocked(graph.groups.size(), 1);
  const auto blockedCut = selectProxyCut(graph, budget, allBlocked);
  require(blockedCut.clusters==l0Clusters && blockedCut.proxyTriangles==blockedCut.l0Triangles,
          "blocking all groups must keep the proxy cut at exact L0");

  // 4-bucket contiguous partition invariant check (matching PackedMesh layout).
  std::vector<uint8_t> inProxy(graph.clusters.size(), 0);
  for(const uint32_t ci : cut1.clusters)
    inProxy[ci] = 1;
  size_t b0 = 0, b1 = 0, b2 = 0, b3 = 0;
  for(uint32_t i=0; i<graph.clusters.size(); ++i) {
    const bool isL0 = graph.clusters[i].level==0;
    if(isL0 && !inProxy[i]) ++b0;
    else if(isL0 && inProxy[i]) ++b1;
    else if(!isL0 && inProxy[i]) ++b2;
    else ++b3;
    }
  require(b0+b1==l0Clusters.size(),"4-bucket L0 prefix must equal exact L0 cluster count");
  require(b1+b2==cut1.clusters.size(),"4-bucket proxy slice must equal exact proxy cluster count");
  require(b0+b1+b2+b3==graph.clusters.size(),"4-bucket layout must cover every cluster once");
  }

void checkClusterPages() {
  // 1. Dense 72x72 wavy hill (10,368 source tris -> multi-page 64 KiB layout + multi-level 4-way BVH).
  Fixture mesh{Model::Hill,{},{},{}};
  const uint32_t side = 72;
  mesh.vertices.reserve(size_t(side+1)*(side+1));
  for(uint32_t z=0; z<=side; ++z) {
    for(uint32_t x=0; x<=side; ++x) {
      const float px = float(x)*32.f + 0.123f;
      const float pz = float(z)*32.f - 0.087f;
      const float py = 60.f*std::sin(float(x)*0.25f)*std::cos(float(z)*0.21f) + 12.f*std::sin(float(x+z)*0.4f);
      const float dpdx = 60.f*0.25f*std::cos(float(x)*0.25f)*std::cos(float(z)*0.21f) + 12.f*0.4f*std::cos(float(x+z)*0.4f);
      const float dpdz = -60.f*0.21f*std::sin(float(x)*0.25f)*std::sin(float(z)*0.21f) + 12.f*0.4f*std::cos(float(x+z)*0.4f);
      const float invLen = 1.f/std::sqrt(dpdx*dpdx + 32.f*32.f + dpdz*dpdz);
      const Point n = {-dpdx*invLen, 32.f*invLen, -dpdz*invLen};
      const uint8_t lum = uint8_t(120 + ((x+z)%40));
      const uint32_t col = uint32_t(lum) | (uint32_t(lum)<<8) | (uint32_t(lum)<<16) | 0xFF000000u;
      mesh.vertices.push_back({{px,py,pz},n,{float(x)/16.f,float(z)/16.f},col});
      }
    }
  mesh.boundary.assign(mesh.vertices.size(),0);
  for(uint32_t z=0; z<side; ++z)
    for(uint32_t x=0; x<side; ++x) {
      const uint32_t v = z*(side+1)+x;
      addQuad(mesh,v,v+1,v+side+2,v+side+1,0);
      }

  const auto graph = build(mesh.vertices,mesh.triangles,mesh.boundary);
  const auto asset = ClusterPages::build(graph, ClusterPages::BuildOptions{
    .minPositionStep   = ClusterPages::DefaultWorldPositionStep,
    .minUvStep         = ClusterPages::MinUvStep,
    .fixedPositionStep = true,
    });
  // Also verify full 3-channel RGB + variable alpha round-trip bit-exactness on a small fixture.
  {
    auto rgbMesh = mesh;
    for(size_t i=0; i<rgbMesh.vertices.size(); ++i) {
      const uint8_t r = uint8_t(50 + (i*7)%180);
      const uint8_t g = uint8_t(30 + (i*13)%200);
      const uint8_t b = uint8_t(20 + (i*19)%210);
      const uint8_t a = uint8_t(180 + (i*5)%75);
      rgbMesh.vertices[i].color = uint32_t(r) | (uint32_t(g)<<8) | (uint32_t(b)<<16) | (uint32_t(a)<<24);
      }
    const auto rgbGraph = build(rgbMesh.vertices,rgbMesh.triangles,rgbMesh.boundary);
    const auto rgbAsset = ClusterPages::build(rgbGraph,{ClusterPages::DefaultWorldPositionStep,ClusterPages::MinUvStep,true});
    const auto rgbDec   = ClusterPages::decodeToGraph(rgbAsset);
    require(ClusterPages::validate(rgbAsset) && rgbDec.clusters.size()==rgbGraph.clusters.size(),
            "RGB+A fixture must validate and preserve cluster count");
  }
  require(ClusterPages::validate(asset),"ClusterPages::validate failed on 72x72 hill");
  require(asset.rootPageCount>=1 && asset.pages.size()>=2,
          "72x72 hill must span at least 2 pages (root + streaming)");
  require(!asset.bvhNodes.empty(),"4-way BVH must be non-empty");

  // Determinism: rebuilding produces identical bytes and FNV-1a digest.
  const auto asset2 = ClusterPages::build(graph, ClusterPages::BuildOptions{
    .minPositionStep   = ClusterPages::DefaultWorldPositionStep,
    .minUvStep         = ClusterPages::MinUvStep,
    .fixedPositionStep = true,
    });
  const uint64_t digest1 = ClusterPages::digest64(asset);
  const uint64_t digest2 = ClusterPages::digest64(asset2);
  require(digest1==digest2 && asset.pageBlob==asset2.pageBlob,
          "ClusterPages::build must be strictly deterministic");

  // Compression ratio >= 4x vs uncompressed GPU PackedMesh buffers (both with colors and uniform white .clod).
  const size_t rawGpuBytes = ClusterPages::uncompressedGpuBytes(graph);
  const double ratioColored = double(rawGpuBytes)/double(asset.pageByteSize());

  auto uniformMesh = mesh;
  for(auto& v : uniformMesh.vertices)
    v.color = 0xFFFFFFFFu;
  const auto uniformGraph = build(uniformMesh.vertices,uniformMesh.triangles,uniformMesh.boundary);
  const auto uniformAsset = ClusterPages::build(uniformGraph, ClusterPages::BuildOptions{
    .minPositionStep = ClusterPages::MinObjectPositionStep,
    .minUvStep       = ClusterPages::MinUvStep,
    });
  require(ClusterPages::validate(uniformAsset),"ClusterPages::validate failed on uniform-color .clod fixture");
  const double ratioClod = double(ClusterPages::uncompressedGpuBytes(uniformGraph))/double(uniformAsset.pageByteSize());
  require(ratioColored>=4.0,"colored .wcb cluster page compression must be >= 4.0x");
  require(ratioClod>=4.0,"uniform-color .clod cluster page compression must be >= 4.0x");

  // Round-trip accuracy & crack-free quantized cluster boundaries.
  const auto decodedGraph = ClusterPages::decodeToGraph(asset);
  require(decodedGraph.clusters.size()==graph.clusters.size(),"decoded graph must preserve cluster count");
  double maxPosErr = 0.0, maxNormalDeg = 0.0, maxUvErr = 0.0;
  for(size_t ci=0; ci<graph.clusters.size(); ++ci) {
    const auto& src = graph.clusters[ci];
    const auto& dst = decodedGraph.clusters[ci];
    require(src.vertexCount==dst.vertexCount && src.triangleCount==dst.triangleCount &&
            src.level==dst.level && src.material==dst.material &&
            src.refinedGroup==dst.refinedGroup && src.parentGroup==dst.parentGroup,
            "decoded cluster metadata mismatch");
    for(uint32_t t=0; t<src.triangleCount; ++t) {
      // Find cyclic rotation matching source triangle corners (verifies exact winding + vertex attributes).
      bool matched = false;
      for(uint32_t rot=0; rot<3; ++rot) {
        bool ok = true;
        double triPosErr = 0.0, triNormDeg = 0.0, triUvErr = 0.0;
        for(uint32_t k=0; k<3; ++k) {
          const uint8_t si = graph.indices[src.indexOffset+t*3+k];
          const uint8_t di = decodedGraph.indices[dst.indexOffset+t*3+((k+rot)%3)];
          const auto& sv = graph.vertices[graph.vertexIndices[src.vertexOffset+si]];
          const auto& dv = decodedGraph.vertices[decodedGraph.vertexIndices[dst.vertexOffset+di]];
          if(sv.color!=dv.color) { ok = false; break; }
          for(size_t a=0; a<3; ++a)
            triPosErr = std::max(triPosErr, std::abs(double(sv.position[a])-double(dv.position[a])));
          if(triPosErr>double(asset.positionStep)*0.5001) { ok = false; break; }
          const double dot = std::clamp(
            double(sv.normal[0])*dv.normal[0]+double(sv.normal[1])*dv.normal[1]+double(sv.normal[2])*dv.normal[2],
            -1.0,1.0);
          triNormDeg = std::max(triNormDeg, std::acos(dot)*180.0/3.141592653589793);
          for(size_t a=0; a<2; ++a)
            triUvErr = std::max(triUvErr, std::abs(double(sv.uv[a])-double(dv.uv[a])));
          }
        if(ok) {
          matched = true;
          maxPosErr = std::max(maxPosErr, triPosErr);
          maxNormalDeg = std::max(maxNormalDeg, triNormDeg);
          maxUvErr = std::max(maxUvErr, triUvErr);
          break;
          }
        }
      require(matched,"decoded triangle must preserve exact winding, color and quantized geometry");
      }
    }
  require(maxPosErr<=double(asset.positionStep)*0.5001,"position quantization exceeded 0.5 grid step");
  require(maxNormalDeg<=0.85,"oct8x2 normal error exceeded 0.85 degrees");
  require(maxUvErr<=double(ClusterPages::MinUvStep)*0.5001,"UV quantization exceeded 0.5 step");

  // 0 cracks across cluster boundaries on decoded quantized graph (exact outer boundary match).
  const auto l0Decoded = extractCutTopology(decodedGraph, selectCut(decodedGraph,{{0,0,0},1080.f,1.6f},0.f));
  size_t openEdges = 0;
  for(const auto& [e,cw] : l0Decoded.edges)
    if(cw.first==1) ++openEdges;
  require(openEdges==size_t(side)*4,"quantized L0 mesh must have 0 internal cracks (only outer perimeter open)");

  // 0 cracks across adjacent world chunk boundaries quantized independently with DefaultWorldPositionStep.
  auto makeChunk = [](uint32_t x0, uint32_t x1) {
    Fixture f{Model::Hill,{},{},{}};
    const uint32_t nx = x1 - x0 + 1, nz = 17;
    for(uint32_t z=0; z<nz; ++z)
      for(uint32_t x=x0; x<=x1; ++x) {
        const float px = float(x)*100.f + 0.37f;
        const float pz = float(z)*100.f - 0.19f;
        const float py = 45.f*std::sin(float(x)*0.3f)*std::cos(float(z)*0.25f) + 0.11f;
        f.vertices.push_back({{px,py,pz},{0,1,0},{float(x)*0.25f,float(z)*0.25f},0xffffffffu});
        }
    f.boundary.assign(f.vertices.size(),0);
    for(uint32_t z=0; z+1<nz; ++z)
      for(uint32_t x=0; x+1<nx; ++x) {
        const uint32_t v = z*nx+x;
        addQuad(f,v,v+1,v+nx+1,v+nx,0);
        }
    return f;
    };
  const auto leftChunk = makeChunk(0,16), rightChunk = makeChunk(16,32);
  const auto leftGraph = build(leftChunk.vertices,leftChunk.triangles,leftChunk.boundary);
  const auto rightGraph = build(rightChunk.vertices,rightChunk.triangles,rightChunk.boundary);
  const auto leftPages = ClusterPages::build(leftGraph,{ClusterPages::DefaultWorldPositionStep,ClusterPages::MinUvStep,true});
  const auto rightPages = ClusterPages::build(rightGraph,{ClusterPages::DefaultWorldPositionStep,ClusterPages::MinUvStep,true});
  const auto leftDec = ClusterPages::decodeToGraph(leftPages);
  const auto rightDec = ClusterPages::decodeToGraph(rightPages);
  const auto leftTop = extractCutTopology(leftDec,selectCut(leftDec,{{0,0,0},1080.f,1.6f},0.f));
  const auto rightTop = extractCutTopology(rightDec,selectCut(rightDec,{{0,0,0},1080.f,1.6f},0.f));
  size_t matchedSeamEdges = 0;
  for(const auto& [e,_] : leftTop.edges)
    if(rightTop.edges.contains(e))
      ++matchedSeamEdges;
  require(matchedSeamEdges==16,"adjacent quantized world chunks must match bit-exact on all 16 seam edges (0 cracks)");

  // Bit-exact BVH cut parity (selectCutBvh == selectCut) across 24 camera views & thresholds.
  const std::array<View,6> views = {{
    {{1152.f, 200.f, 1152.f}, 1440.f, 1.73f},
    {{0.f,    400.f, -800.f}, 1440.f, 1.73f},
    {{2800.f, 1200.f, 3200.f}, 1440.f, 1.73f},
    {{5000.f, 3000.f, 5000.f}, 1080.f, 1.50f},
    {{1152.f, 60.f, 200.f}, 1440.f, 1.73f, {0.f,0.f,1.f}, 1400.f, 120.f},
    {{-2000.f, 800.f, 1152.f}, 720.f, 1.20f},
    }};
  const std::array<float,4> thresholds = {0.f, 1.f, 4.f, Infinity};
  uint64_t totalPruned = 0;
  for(const auto& view : views) {
    for(const float t : thresholds) {
      const auto expectedCut = selectCut(graph,view,t);
      ClusterPages::BvhCutStats st {};
      const auto bvhCut = ClusterPages::selectCutBvh(asset,view,t,{},nullptr,&st);
      require(bvhCut==expectedCut,"ClusterPages::selectCutBvh diverged from ClusterLod::selectCut");
      totalPruned += st.nodesPruned;
      }
    }
  require(totalPruned>0,"4-way BVH traversal must prune subtrees across camera views");

  // Partial-residency streaming fuzz test: progressively enable streaming pages in DAG prefix order
  // and verify 0 cracks, 0 holes, 0 double-draws on every single intermediate cut.
  std::vector<uint8_t> resident(asset.pages.size(),0u);
  for(uint32_t p=0; p<asset.rootPageCount; ++p)
    resident[p] = 1u;
  auto outerBoundaryOf = [](const CutTopology& top) {
    std::map<Edge,std::pair<int,int>> open;
    for(const auto& [e,cw] : top.edges)
      if(cw.first!=2 || cw.second!=0)
        open.emplace(e,cw);
    return open;
    };
  const auto expectedOuter = outerBoundaryOf(l0Decoded);
  const View closeView{{1152.f, 160.f, 1152.f}, 1440.f, 1.73f};

  for(size_t step=0; step<=asset.pages.size(); ++step) {
    std::vector<uint32_t> requests;
    const auto cut = ClusterPages::selectCutBvh(asset,closeView,1.f,resident,&requests);
    require(!cut.empty(),"partial-residency cut must never be empty");
    const auto cutTop = extractCutTopology(decodedGraph,cut);
    require(outerBoundaryOf(cutTop)==expectedOuter,
            "partial-residency streaming cut introduced a crack, hole or double-draw");
    if(requests.empty())
      break;
    // Install the first requested page whose dependencies are all resident.
    bool installed = false;
    for(uint32_t pid : requests) {
      if(resident[pid])
        continue;
      const auto& ph = asset.pages[pid];
      bool depsOk = true;
      for(uint32_t d=0; d<ph.depCount; ++d)
        if(!resident[asset.pageDeps[ph.depOffset+d]])
          depsOk = false;
      if(depsOk) {
        resident[pid] = 1u;
        installed = true;
        break;
        }
      }
    require(installed,"streaming feedback must always include at least one dependency-ready page");
    }

  // Verify quantized cluster bounds strictly contain all decoded quantized vertices
  // and shared UVs across clusters with different UV spans decode bit-identically.
  for(size_t ci=0; ci<decodedGraph.clusters.size(); ++ci) {
    const auto& c = decodedGraph.clusters[ci];
    for(uint32_t i=0; i<c.vertexCount; ++i) {
      const auto& v = decodedGraph.vertices[decodedGraph.vertexIndices[c.vertexOffset+i]];
      const double dx = double(v.position[0]) - double(c.bounds.center[0]);
      const double dy = double(v.position[1]) - double(c.bounds.center[1]);
      const double dz = double(v.position[2]) - double(c.bounds.center[2]);
      require(std::sqrt(dx*dx + dy*dy + dz*dz) <= double(c.bounds.radius) + 1e-5,
              "quantized vertex escaped its cluster bounding sphere");
      }
    }
  {
    // Two clusters sharing U=0.0007 with different UV spans (0.5 vs 2.5) must decode shared U bit-identically.
    Graph uvGraph;
    uvGraph.vertices = {
      {{0.f,0.f,0.f},{0,1,0},{0.0007f,0.f},0xffffffffu},
      {{10.f,0.f,0.f},{0,1,0},{0.5007f,0.f},0xffffffffu},
      {{0.f,0.f,10.f},{0,1,0},{0.0007f,0.5f},0xffffffffu},
      {{0.f,0.f,0.f},{0,1,0},{0.0007f,0.f},0xffffffffu},
      {{-10.f,0.f,0.f},{0,1,0},{2.5007f,0.f},0xffffffffu},
      {{0.f,0.f,10.f},{0,1,0},{0.0007f,2.5f},0xffffffffu},
      };
    uvGraph.vertexIndices = {0,1,2, 3,4,5};
    uvGraph.indices = {0,1,2, 0,1,2};
    uvGraph.groups = {{{{0,0,0},20.f},Infinity}};
    uvGraph.clusters = {
      {{{3.f,0.f,3.f},8.f},0,0,NoGroup,0,0,0,3,1},
      {{{-3.f,0.f,3.f},8.f},0,0,NoGroup,0,3,3,3,1},
      };
    const auto uvAsset = ClusterPages::build(uvGraph);
    const auto uvDec = ClusterPages::decodeToGraph(uvAsset);
    const auto uA = uvDec.vertices[uvDec.vertexIndices[uvDec.clusters[0].vertexOffset + uvDec.indices[0]]].uv[0];
    bool foundSameU = false;
    for(uint32_t i=0; i<3; ++i) {
      const auto& va = uvDec.vertices[uvDec.vertexIndices[uvDec.clusters[0].vertexOffset + i]];
      for(uint32_t j=0; j<3; ++j) {
        const auto& vb = uvDec.vertices[uvDec.vertexIndices[uvDec.clusters[1].vertexOffset + j]];
        if(va.position==vb.position && va.uv[0]==vb.uv[0] && va.uv[1]==vb.uv[1])
          foundSameU = true;
        }
      }
    (void)uA;
    require(foundSameU,"shared UV across clusters with different UV spans must decode bit-identically");
  }

  // Adversarial malformed page rejection: vertexBitStride smaller than component widths,
  // vertexWordOffset at end of page, or cyclic BVH must be rejected by validate().
  {
    auto badAsset = asset;
    const auto& ph0 = badAsset.pages[0];
    ClusterPages::InPageHeader hdr0 {};
    std::memcpy(&hdr0, badAsset.pageBlob.data() + ph0.blobOffset, sizeof(hdr0));
    const size_t clOff = size_t(ph0.blobOffset) + size_t(hdr0.clusterTableWordOffset) * 4u;
    ClusterPages::InPageCluster cl0 {};
    std::memcpy(&cl0, badAsset.pageBlob.data() + clOff, sizeof(cl0));
    cl0.bitCounts = (cl0.bitCounts & ~0x1Fu) | 31u; // posBitsX = 31
    cl0.colorBitsAndStride &= ~(0xFFu << 16u);      // vertexBitStride = 0
    cl0.dataOffsets = (cl0.dataOffsets & ~0xFFFFu) | ((ph0.byteSize / 4u) & 0xFFFFu);
    std::memcpy(badAsset.pageBlob.data() + clOff, &cl0, sizeof(cl0));
    require(!ClusterPages::validate(badAsset),
            "validate() must reject cluster whose component bit widths exceed vertexBitStride");
    ClusterPages::DecodedCluster dc;
    std::span<const uint8_t> badPage(badAsset.pageBlob.data() + ph0.blobOffset, ph0.byteSize);
    require(!ClusterPages::decodeCluster(badPage, 0u, dc),
            "decodeCluster() must reject cluster whose component bit widths exceed vertexBitStride");

    auto cyclicAsset = asset;
    cyclicAsset.bvhNodes[0].children[0].childIndex = 0u;
    cyclicAsset.bvhNodes[0].children[0].flagsAndCount = 1u; // internal self-loop on root node 0
    require(!ClusterPages::validate(cyclicAsset),
            "validate() must reject a cyclic BVH");
  }

  std::cout << "cluster-pages: digest=0x" << std::hex << digest1 << std::dec
            << " pages=" << asset.pages.size() << " (root=" << asset.rootPageCount << ")"
            << " bvhNodes=" << asset.bvhNodes.size()
            << " ratioWcb=" << ratioColored << "x ratioClod=" << ratioClod << "x\n";
  }

void checkClusterPageLru() {
  // Multi-level page DAG under tight 6-slot budget (2 pinned roots + 4 streaming slots).
  ClusterPageLru lru(6u, 3u);
  const uint32_t root0 = lru.registerPage(true, {});
  const uint32_t root1 = lru.registerPage(true, {});
  const uint32_t midA  = lru.registerPage(false, {root0});
  const uint32_t midB  = lru.registerPage(false, {root0, root1});
  const uint32_t midC  = lru.registerPage(false, {root1});
  const uint32_t leafA = lru.registerPage(false, {midA});
  const uint32_t leafB = lru.registerPage(false, {midA, midB});
  const uint32_t leafC = lru.registerPage(false, {midB});
  const uint32_t leafD = lru.registerPage(false, {midC});
  const std::array<uint32_t, 9> allPages = {root0, root1, midA, midB, midC, leafA, leafB, leafC, leafD};

  // Installing a child before its dependency must be rejected.
  require(lru.install(midA, 1u) == ClusterPageLru::InvalidSlot,
          "LRU must reject installing a page whose dependency is not resident");
  require(lru.install(root0, 1u) != ClusterPageLru::InvalidSlot, "root0 install failed");
  require(lru.install(root1, 1u) != ClusterPageLru::InvalidSlot, "root1 install failed");
  require(lru.install(leafA, 1u) == ClusterPageLru::InvalidSlot,
          "LRU must reject installing leafA before midA");

  // Fill remaining 4 slots: midA, midB, leafA, leafB.
  require(lru.install(midA, 1u) != ClusterPageLru::InvalidSlot, "midA install failed");
  require(lru.install(midB, 1u) != ClusterPageLru::InvalidSlot, "midB install failed");
  require(lru.install(leafA, 1u) != ClusterPageLru::InvalidSlot, "leafA install failed");
  require(lru.install(leafB, 2u) != ClusterPageLru::InvalidSlot, "leafB install failed");
  require(lru.residentCount() == 6u && lru.allocatedSlots() == 6u, "pool must be full at 6 slots");
  require(lru.checkInvariants(), "LRU invariants failed after fill");

  // Fence lag = 3: at frame 4, pages last used at frame 1 (1 + 3 >= 4) cannot be evicted yet.
  require(lru.install(midC, 4u) == ClusterPageLru::InvalidSlot,
          "LRU evicted a page still inside the in-flight fence lag window");

  // At frame 5, leafA (lastUsed=1, 1+3 < 5, residentChildCount=0) is the oldest leaf and must be evicted
  // BEFORE midA (which still has leafB as a resident child).
  uint32_t evicted = ClusterPageLru::InvalidSlot;
  require(lru.install(midC, 5u, &evicted) != ClusterPageLru::InvalidSlot, "midC install at frame 5 failed");
  require(evicted == leafA, "LRU must evict oldest resident leaf (leafA), never an internal ancestor");
  require(lru.isResident(root0) && lru.isResident(root1) && lru.isResident(midA) && lru.isResident(midB),
          "LRU broke DAG prefix or evicted a pinned root");
  require(lru.checkInvariants(), "LRU invariants failed after eviction");
  require(lru.reloadCount() == 0u, "failed requests and first installs must not count as reloads");
  require(lru.install(leafA, 9u) != ClusterPageLru::InvalidSlot && lru.reloadCount() == 1u,
          "reinstalling an evicted leaf must count once");
  require(lru.install(leafA, 9u) != ClusterPageLru::InvalidSlot && lru.reloadCount() == 1u,
          "touching a resident leaf must not count as a reload");

  // 600-frame randomized stress loop exercising touches, installs, leaf-first evictions, and reloads.
  std::mt19937 rng(0xC1057E8u);
  uint64_t installs = 0;
  for(uint64_t frame = 10u; frame < 610u; ++frame) {
    // Touch 2 random resident pages (propagates to dependencies).
    for(int t = 0; t < 2; ++t)
      lru.touch(allPages[rng() % allPages.size()], frame);
    // Request 2 random streaming pages.
    for(int r = 0; r < 2; ++r) {
      const uint32_t cand = allPages[2u + (rng() % (allPages.size() - 2u))];
      if(!lru.isResident(cand) && lru.depsResident(cand)) {
        if(lru.install(cand, frame) != ClusterPageLru::InvalidSlot)
          ++installs;
        }
      }
    require(lru.allocatedSlots() <= 6u && lru.residentCount() <= 6u, "LRU exceeded hard maxSlots cap");
    require(lru.isResident(root0) && lru.isResident(root1), "LRU evicted a pinned root page");
    require(lru.checkInvariants(), "LRU violated DAG prefix invariant during stress loop");
    }
  require(lru.evictionCount() > 20u && installs > 20u,
          "LRU stress loop did not exercise repeated evictions and reloads");

  // Root budget reservation guard prevents oversubscribing pinned root pages.
  require(lru.reservedRoots() == 2u && lru.canReserveRoots(4u) && !lru.canReserveRoots(5u),
          "LRU must reject root reservations that exceed maxSlots");

  // Unregistering leaves before ancestors cleanly frees all slots and recycles IDs.
  const uint32_t tableSizeBeforeUnreg = lru.pageTableSize();
  for(size_t i = allPages.size(); i > 0; --i)
    lru.unregisterPage(allPages[i - 1u]);
  require(lru.residentCount() == 0u && lru.rootResidentCount() == 0u && lru.reservedRoots() == 0u && lru.checkInvariants(),
          "LRU unregisterPage left dangling residency counts");

  // Verify freePageIds_ reuse: registering the same count of pages must not grow pageTableSize().
  std::vector<uint32_t> reusedIds;
  reusedIds.reserve(allPages.size());
  for(size_t i = 0; i < allPages.size(); ++i)
    reusedIds.push_back(lru.registerPage(i < 2u, {}));
  require(lru.pageTableSize() == tableSizeBeforeUnreg,
          "LRU registerPage did not recycle freed page IDs");
  const auto reloads = lru.reloadCount();
  require(lru.install(reusedIds.front(), 610u) != ClusterPageLru::InvalidSlot && lru.reloadCount() == reloads,
          "reused IDs must not inherit upload history");
  lru.resetUploadHistory();
  require(lru.reloadCount() == 0u, "device reset must clear the reload count");

  // Verify leaf-only LRU under deep pinned parent chain: parent transitions 0->1 (unlinked from LRU)
  // and 1->0 (re-inserted into LRU and evictable once fence lag expires).
  lru.reset(4u);
  const uint32_t pRoot = lru.registerPage(true, {});
  const uint32_t pMid  = lru.registerPage(false, {pRoot});
  const uint32_t pLeaf = lru.registerPage(false, {pMid});
  const uint32_t pAlt1 = lru.registerPage(false, {pRoot});
  const uint32_t pAlt2 = lru.registerPage(false, {pRoot});
  require(lru.install(pRoot, 1u) != ClusterPageLru::InvalidSlot, "pRoot install failed");
  require(lru.install(pMid, 1u) != ClusterPageLru::InvalidSlot, "pMid install failed");
  require(lru.pages()[pMid].inLru, "pMid must be in leaf-only LRU while residentChildCount == 0");
  require(lru.install(pLeaf, 2u) != ClusterPageLru::InvalidSlot, "pLeaf install failed");
  require(!lru.pages()[pMid].inLru && lru.pages()[pLeaf].inLru,
          "pMid must unlink from LRU on 0->1 child transition while pLeaf enters LRU");
  require(lru.install(pAlt1, 10u) != ClusterPageLru::InvalidSlot, "pAlt1 install failed");
  // Pool is full (4 slots: pRoot, pMid@1, pLeaf@2, pAlt1@10). Installing pAlt2 at frame 11 must evict pLeaf (2+3<11),
  // which transitions pMid 1->0 and re-inserts pMid into LRU!
  uint32_t evLeaf = ClusterPageLru::InvalidSlot;
  require(lru.install(pAlt2, 11u, &evLeaf) != ClusterPageLru::InvalidSlot && evLeaf == pLeaf,
          "pAlt2 must evict leaf pLeaf without scanning pinned parent pMid");
  require(lru.pages()[pMid].inLru && lru.checkInvariants(),
          "pMid must re-enter leaf-only LRU on 1->0 child transition");
  // Now installing pLeaf's sibling pAlt3 at frame 12 can evict pMid (lastUsed=1, 1+3<12) directly at lruHead_!
  const uint32_t pAlt3 = lru.registerPage(false, {pRoot});
  uint32_t evMid = ClusterPageLru::InvalidSlot;
  require(lru.install(pAlt3, 12u, &evMid) != ClusterPageLru::InvalidSlot && evMid == pMid,
          "pMid must be evicted as oldest leaf once its only child was evicted");
  require(lru.checkInvariants(), "LRU invariants failed after parent-to-leaf eviction");

  std::cout << "cluster-page-lru: installs=" << installs << " evictions=" << lru.evictionCount() << '\n';
  }

void checkDisplacementSmoothNormalsAndBounds() {
  // 1. Displacement::Params math & packing contracts.
  {
    Displacement::Params p;
    require(!p.enabled() && p.maxAbsCm() == 0.f && p.minOffsetCm() == 0.f && p.maxOffsetCm() == 0.f,
            "default displacement params must be disabled with zero bounds");
    p.scaleCm = 10.f;
    p.center  = 0.5f;
    require(p.enabled() && std::abs(p.maxAbsCm() - 5.f) < 1e-6f &&
            std::abs(p.minOffsetCm() + 5.f) < 1e-6f && std::abs(p.maxOffsetCm() - 5.f) < 1e-6f,
            "symmetric displacement center=0.5 must split range evenly");
    p.center = 0.25f;
    require(std::abs(p.maxAbsCm() - 7.5f) < 1e-6f &&
            std::abs(p.minOffsetCm() + 2.5f) < 1e-6f && std::abs(p.maxOffsetCm() - 7.5f) < 1e-6f,
            "asymmetric displacement center=0.25 must report max(|1-center|,|center|)*scale");
    p.center = 0.0f;
    require(std::abs(p.maxAbsCm() - 10.f) < 1e-6f, "center=0 displacement must report full scale_cm");
    require(std::abs(p.fadeWeight(0.f) - 1.f) < 1e-6f &&
            std::abs(p.fadeWeight(800.f) - 1.f) < 1e-6f &&
            std::abs(p.fadeWeight(1200.f) - 0.5f) < 1e-5f &&
            std::abs(p.fadeWeight(1600.f) - 0.f) < 1e-6f &&
            std::abs(p.fadeWeight(2500.f) - 0.f) < 1e-6f,
            "displacement fade curve must be 1 up to fade_start, 0.5 at midpoint, 0 past fade_end");

    p.center = 0.375f;
    p.maxSubdiv = 6;
    p.fadeStartCm = 650.f;
    p.fadeEndCm = 1950.f;
    const uint32_t packedP = p.packParams();
    const uint32_t packedF = p.packFade();
    require(std::abs(Displacement::Params::unpackCenter(packedP) - 0.375f) < 1e-4f &&
            Displacement::Params::unpackMaxSubdiv(packedP) == 6u &&
            Displacement::Params::unpackFadeStartCm(packedF) == 650.f &&
            Displacement::Params::unpackFadeEndCm(packedF) == 1950.f,
            "displacement GPU packing must round-trip cleanly");
    bool sw = false;
    require(Displacement::parseSwitch("1", sw) && sw &&
            Displacement::parseSwitch("off", sw) && !sw &&
            !Displacement::parseSwitch("maybe", sw),
            "displacement switch parser must accept standard booleans and reject invalid values");
  }

  // 2. Hard-edge 90-degree stone block (6 faces, 20x20 grid per face, UV seams, 2 materials, asymmetric
  //    diagonal triangulation) -> multi-level ClusterLod DAG + ClusterPages with maxDisplacement = 10 cm.
  constexpr int N = 20;
  constexpr float Half = 100.f;
  constexpr float MaxDispCm = 10.f;
  std::vector<Vertex> verts;
  std::vector<Triangle> tris;
  struct FaceSpec { Point origin, uAxis, vAxis, normal; uint32_t mat; bool flipDiag; };
  const std::array<FaceSpec, 6> faces = {{
    {{-Half, -Half,  Half}, { 2*Half, 0, 0}, {0,  2*Half, 0}, { 0,  0,  1}, 0u, false}, // +Z
    {{ Half, -Half, -Half}, {-2*Half, 0, 0}, {0,  2*Half, 0}, { 0,  0, -1}, 0u, true }, // -Z
    {{ Half, -Half,  Half}, {0, 0, -2*Half}, {0,  2*Half, 0}, { 1,  0,  0}, 1u, true }, // +X (mat 1)
    {{-Half, -Half, -Half}, {0, 0,  2*Half}, {0,  2*Half, 0}, {-1,  0,  0}, 1u, false}, // -X (mat 1)
    {{-Half,  Half,  Half}, { 2*Half, 0, 0}, {0, 0, -2*Half}, { 0,  1,  0}, 0u, true }, // +Y
    {{-Half, -Half, -Half}, { 2*Half, 0, 0}, {0, 0,  2*Half}, { 0, -1,  0}, 1u, false}, // -Y (mat 1)
    }};
  for(const auto& f : faces) {
    const uint32_t base = uint32_t(verts.size());
    for(int y = 0; y <= N; ++y) {
      const float tv = float(y) / float(N);
      for(int x = 0; x <= N; ++x) {
        const float tu = float(x) / float(N);
        Point pos = {
          f.origin[0] + f.uAxis[0] * tu + f.vAxis[0] * tv,
          f.origin[1] + f.uAxis[1] * tu + f.vAxis[1] * tv,
          f.origin[2] + f.uAxis[2] * tu + f.vAxis[2] * tv,
          };
        verts.push_back({pos, f.normal, {tu * 2.f, tv * 2.f}, 0xffffffffu});
        }
      }
    for(int y = 0; y < N; ++y) {
      for(int x = 0; x < N; ++x) {
        const uint32_t i00 = base + uint32_t(y * (N + 1) + x);
        const uint32_t i10 = i00 + 1u;
        const uint32_t i01 = i00 + uint32_t(N + 1);
        const uint32_t i11 = i01 + 1u;
        if(f.flipDiag) {
          tris.push_back({{i00, i10, i01}, f.mat, false});
          tris.push_back({{i10, i11, i01}, f.mat, false});
          } else {
          tris.push_back({{i00, i10, i11}, f.mat, false});
          tris.push_back({{i00, i11, i01}, f.mat, false});
          }
        }
      }
    }

  const auto cubeGraph = ClusterLod::build(verts, tris, std::vector<uint8_t>(verts.size(), 0u));
  const std::array<float, 2> dispPads = {MaxDispCm, MaxDispCm};
  const auto cubeAsset = ClusterPages::build(cubeGraph, ClusterPages::BuildOptions{
    .minPositionStep           = ClusterPages::MinObjectPositionStep,
    .minUvStep                 = ClusterPages::MinUvStep,
    .materialMaxDisplacementCm = dispPads,
    });
  require(ClusterPages::validate(cubeAsset), "hard-edge displaced cube ClusterPages must validate");
  const auto cubeAsset2 = ClusterPages::build(cubeGraph, ClusterPages::BuildOptions{
    .minPositionStep           = ClusterPages::MinObjectPositionStep,
    .minUvStep                 = ClusterPages::MinUvStep,
    .materialMaxDisplacementCm = dispPads,
    });
  require(ClusterPages::digest64(cubeAsset) == ClusterPages::digest64(cubeAsset2),
          "smooth-normal ClusterPages build must be strictly deterministic");

  struct QKey {
    int32_t x, y, z;
    bool operator<(const QKey& o) const {
      if(x != o.x) return x < o.x;
      if(y != o.y) return y < o.y;
      return z < o.z;
      }
    };
  std::map<QKey, Point> canonicalSmooth;
  uint32_t smoothFlagClusters = 0u;
  uint32_t zeroOverheadClusters = 0u;
  uint32_t cornersChecked = 0u;
  double maxSeamGap = 0.0;

  // Walk every cluster in every page and verify:
  //   a) identical smoothNormals at every shared quantized position across ALL clusters, materials, UV seams & LODs
  //   b) 0-gap displaced vertices at +/-10 cm
  //   c) 90-degree corners point along (+/-1,+/-1,+/-1)/sqrt(3)
  //   d) every displaced vertex (+/-10 cm) stays strictly inside cluster, page, and BVH root spheres.
  std::vector<ClusterLod::Sphere> pageSpheres(cubeAsset.pages.size());
  for(uint32_t pid = 0; pid < cubeAsset.pages.size(); ++pid) {
    const auto& ph = cubeAsset.pages[pid];
    pageSpheres[pid] = ph.bounds;
    std::span<const uint8_t> pageBytes(cubeAsset.pageBlob.data() + ph.blobOffset, ph.byteSize);
    ClusterPages::InPageHeader hdr {};
    std::memcpy(&hdr, pageBytes.data(), sizeof(hdr));
    for(uint32_t ci = 0; ci < ph.clusterCount; ++ci) {
      ClusterPages::InPageCluster clHdr {};
      std::memcpy(&clHdr, pageBytes.data() + size_t(hdr.clusterTableWordOffset) * 4u + size_t(ci) * sizeof(clHdr),
                  sizeof(clHdr));
      if((clHdr.clusterFlags() & ClusterPages::ClusterFlagSmoothNormal) != 0u)
        ++smoothFlagClusters;
      else
        ++zeroOverheadClusters;

      ClusterPages::DecodedCluster dc;
      require(ClusterPages::decodeCluster(pageBytes, ci, dc), "decodeCluster failed on displaced cube");
      require(dc.smoothNormals.size() == dc.vertices.size(), "decoded smoothNormals count mismatch");

      for(size_t vi = 0; vi < dc.vertices.size(); ++vi) {
        const auto& v = dc.vertices[vi];
        const auto& sn = dc.smoothNormals[vi];
        const QKey qk = {
          ClusterPages::quantizeCoord(v.position[0], cubeAsset.positionStep),
          ClusterPages::quantizeCoord(v.position[1], cubeAsset.positionStep),
          ClusterPages::quantizeCoord(v.position[2], cubeAsset.positionStep),
          };
        if(const auto it = canonicalSmooth.find(qk); it == canonicalSmooth.end()) {
          canonicalSmooth.emplace(qk, sn);
          } else {
          // Displace both copies by +10 cm and -10 cm and verify 0 gap!
          for(float dir : {MaxDispCm, -MaxDispCm}) {
            const double dx = double(sn[0] - it->second[0]) * double(dir);
            const double dy = double(sn[1] - it->second[1]) * double(dir);
            const double dz = double(sn[2] - it->second[2]) * double(dir);
            maxSeamGap = std::max(maxSeamGap, std::sqrt(dx * dx + dy * dy + dz * dz));
            }
          require(sn == it->second,
                  "shared vertex across hard edge/UV/material/LOD seam must decode bit-identical smooth normal");
          }

        // Check 90-degree cube corners: (|x|,|y|,|z|) == (Half, Half, Half) -> diagonal normal.
        if(std::abs(std::abs(v.position[0]) - Half) < 1e-2f &&
           std::abs(std::abs(v.position[1]) - Half) < 1e-2f &&
           std::abs(std::abs(v.position[2]) - Half) < 1e-2f) {
          const float invSqrt3 = 1.f / std::sqrt(3.f);
          const float sx = v.position[0] > 0.f ? invSqrt3 : -invSqrt3;
          const float sy = v.position[1] > 0.f ? invSqrt3 : -invSqrt3;
          const float sz = v.position[2] > 0.f ? invSqrt3 : -invSqrt3;
          const float dotCorner = sn[0] * sx + sn[1] * sy + sn[2] * sz;
          require(dotCorner > 0.995f,
                  "90-degree hard corner smooth normal must point along symmetric (+/-1,+/-1,+/-1)/sqrt(3) bisector");
          ++cornersChecked;
          }

        // Offline bounds inflation check: displaced vertices at +/-MaxDispCm must stay inside cluster & page spheres.
        for(float dir : {MaxDispCm, -MaxDispCm}) {
          const double px = double(v.position[0]) + double(sn[0]) * double(dir);
          const double py = double(v.position[1]) + double(sn[1]) * double(dir);
          const double pz = double(v.position[2]) + double(sn[2]) * double(dir);
          const auto inSphere = [&](const ClusterLod::Sphere& s) {
            const double dx = px - double(s.center[0]);
            const double dy = py - double(s.center[1]);
            const double dz = pz - double(s.center[2]);
            return std::sqrt(dx * dx + dy * dy + dz * dz) <= double(s.radius) + 1e-3;
            };
          require(inSphere(dc.meta.bounds), "displaced vertex (+/-10 cm) escaped inflated cluster bounding sphere");
          require(inSphere(ph.bounds), "displaced vertex (+/-10 cm) escaped inflated page bounding sphere");
          }
        }
      }
    }
  require(smoothFlagClusters > 0u, "hard-edge cube must encode smooth normals on edge/corner clusters");
  require(zeroOverheadClusters > 0u, "interior flat face clusters must keep 0-bit smooth normal overhead");
  require(cornersChecked >= 24u, "all 8 corners x 3 faces must be verified");
  require(maxSeamGap == 0.0, "hard-edge/UV/material seams must have 0.0 cm displacement crack gap");

  // Verify BVH hierarchy bounds strictly enclose all leaf spheres (and thus all +/-10 cm displaced vertices).
  for(const auto& node : cubeAsset.bvhNodes) {
    for(const auto& ch : node.children) {
      if(!ch.isValid() || !ch.isLeaf())
        continue;
      const auto& ph = cubeAsset.pages[ch.leafPageId()];
      std::span<const uint8_t> pageBytes(cubeAsset.pageBlob.data() + ph.blobOffset, ph.byteSize);
      for(uint32_t k = 0; k < ch.leafClusterCount(); ++k) {
        ClusterPages::DecodedCluster dc;
        require(ClusterPages::decodeCluster(pageBytes, ch.leafClusterStart() + k, dc), "leaf decode failed");
        for(size_t vi = 0; vi < dc.vertices.size(); ++vi) {
          for(float dir : {MaxDispCm, -MaxDispCm}) {
            const double dx = double(dc.vertices[vi].position[0]) + double(dc.smoothNormals[vi][0]) * double(dir) - double(ch.bounds.center[0]);
            const double dy = double(dc.vertices[vi].position[1]) + double(dc.smoothNormals[vi][1]) * double(dir) - double(ch.bounds.center[1]);
            const double dz = double(dc.vertices[vi].position[2]) + double(dc.smoothNormals[vi][2]) * double(dir) - double(ch.bounds.center[2]);
            require(std::sqrt(dx * dx + dy * dy + dz * dz) <= double(ch.bounds.radius) + 1e-3,
                    "displaced vertex (+/-10 cm) escaped BVH leaf sphere");
            }
          }
        }
      }
    }

  // 3. Adversarial malformed ClusterFlagSmoothNormal page with truncated vertexBitStride must be rejected.
  {
    auto bad = cubeAsset;
    bool corrupted = false;
    for(const auto& ph : bad.pages) {
      ClusterPages::InPageHeader hdr {};
      std::memcpy(&hdr, bad.pageBlob.data() + ph.blobOffset, sizeof(hdr));
      for(uint32_t ci = 0; ci < ph.clusterCount; ++ci) {
        const size_t off = size_t(ph.blobOffset) + size_t(hdr.clusterTableWordOffset) * 4u + size_t(ci) * sizeof(ClusterPages::InPageCluster);
        ClusterPages::InPageCluster cl {};
        std::memcpy(&cl, bad.pageBlob.data() + off, sizeof(cl));
        if((cl.clusterFlags() & ClusterPages::ClusterFlagSmoothNormal) != 0u) {
          const uint32_t oldStride = cl.vertexBitStride();
          cl.colorBitsAndStride = (cl.colorBitsAndStride & ~(0xFFu << 16u)) | ((oldStride - 16u) << 16u);
          std::memcpy(bad.pageBlob.data() + off, &cl, sizeof(cl));
          corrupted = true;
          break;
          }
        }
      if(corrupted)
        break;
      }
    require(corrupted, "must find a smooth-normal cluster to test malformed stride rejection");
    require(!ClusterPages::validate(bad),
            "validate() must reject ClusterFlagSmoothNormal cluster whose vertexBitStride omits smooth normal bits");
  }

  // 4. Cross-chunk .wcb smooth normal parity: horizontal ground (chunk A, x<=0) meeting vertical wall (chunk B, x==0).
  {
    Graph chunkA, chunkB;
    // Chunk A: horizontal quad on y=0, x in [-100, 0], z in [0, 100], shading normal (0, 1, 0).
    chunkA.vertices = {
      {{-100.f, 0.f,   0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f}, 0xffffffffu},
      {{   0.f, 0.f,   0.f}, {0.f, 1.f, 0.f}, {1.f, 0.f}, 0xffffffffu},
      {{   0.f, 0.f, 100.f}, {0.f, 1.f, 0.f}, {1.f, 1.f}, 0xffffffffu},
      {{-100.f, 0.f, 100.f}, {0.f, 1.f, 0.f}, {0.f, 1.f}, 0xffffffffu},
      };
    chunkA.vertexIndices = {0, 1, 2, 3};
    chunkA.indices = {0, 1, 2, 0, 2, 3};
    chunkA.groups = {{{{-50.f, 0.f, 50.f}, 80.f}, Infinity}};
    chunkA.clusters = {{{{-50.f, 0.f, 50.f}, 80.f}, 0u, 0u, NoGroup, 0u, 0u, 0u, 4u, 2u}};

    // Chunk B: vertical wall at x=0, y in [0, 100], z in [0, 100], shading normal (-1, 0, 0).
    chunkB.vertices = {
      {{0.f,   0.f,   0.f}, {-1.f, 0.f, 0.f}, {0.f, 0.f}, 0xffffffffu},
      {{0.f, 100.f,   0.f}, {-1.f, 0.f, 0.f}, {0.f, 1.f}, 0xffffffffu},
      {{0.f, 100.f, 100.f}, {-1.f, 0.f, 0.f}, {1.f, 1.f}, 0xffffffffu},
      {{0.f,   0.f, 100.f}, {-1.f, 0.f, 0.f}, {1.f, 0.f}, 0xffffffffu},
      };
    chunkB.vertexIndices = {0, 1, 2, 3};
    chunkB.indices = {0, 1, 2, 0, 2, 3};
    chunkB.groups = {{{{0.f, 50.f, 50.f}, 80.f}, Infinity}};
    chunkB.clusters = {{{{0.f, 50.f, 50.f}, 80.f}, 0u, 0u, NoGroup, 0u, 0u, 0u, 4u, 2u}};

    ClusterPages::SmoothNormalAccumulator worldAcc(ClusterPages::DefaultWorldPositionStep);
    auto feed = [&](const Graph& g) {
      for(const auto& c : g.clusters) {
        for(uint32_t t = 0; t < c.triangleCount; ++t) {
          const auto& v0 = g.vertices[g.vertexIndices[c.vertexOffset + g.indices[c.indexOffset + t * 3u + 0u]]];
          const auto& v1 = g.vertices[g.vertexIndices[c.vertexOffset + g.indices[c.indexOffset + t * 3u + 1u]]];
          const auto& v2 = g.vertices[g.vertexIndices[c.vertexOffset + g.indices[c.indexOffset + t * 3u + 2u]]];
          worldAcc.addTriangle(v0.position, v1.position, v2.position, v0.normal, v1.normal, v2.normal, true);
          }
        }
      };
    feed(chunkA);
    feed(chunkB);
    std::vector<Point> smoothA(chunkA.vertices.size()), smoothB(chunkB.vertices.size());
    for(size_t i = 0; i < chunkA.vertices.size(); ++i)
      smoothA[i] = worldAcc.resolve(chunkA.vertices[i].position, chunkA.vertices[i].normal);
    for(size_t i = 0; i < chunkB.vertices.size(); ++i)
      smoothB[i] = worldAcc.resolve(chunkB.vertices[i].position, chunkB.vertices[i].normal);

    const auto pagesA = ClusterPages::build(chunkA, {ClusterPages::DefaultWorldPositionStep, ClusterPages::MinUvStep, true, {}, smoothA});
    const auto pagesB = ClusterPages::build(chunkB, {ClusterPages::DefaultWorldPositionStep, ClusterPages::MinUvStep, true, {}, smoothB});
    ClusterPages::DecodedCluster decA, decB;
    require(ClusterPages::decodeCluster(std::span<const uint8_t>(pagesA.pageBlob.data(), pagesA.pages[0].byteSize), 0u, decA) &&
            ClusterPages::decodeCluster(std::span<const uint8_t>(pagesB.pageBlob.data(), pagesB.pages[0].byteSize), 0u, decB),
            "cross-chunk smooth normal pages must decode cleanly");
    uint32_t matchedSeamVerts = 0u;
    for(size_t ia = 0; ia < decA.vertices.size(); ++ia) {
      for(size_t ib = 0; ib < decB.vertices.size(); ++ib) {
        if(decA.vertices[ia].position == decB.vertices[ib].position) {
          require(decA.smoothNormals[ia] == decB.smoothNormals[ib],
                  "cross-chunk 90-degree seam must produce bit-identical smooth displacement normals");
          const float dot45 = decA.smoothNormals[ia][0] * (-0.70710678f) + decA.smoothNormals[ia][1] * 0.70710678f;
          require(dot45 > 0.995f, "cross-chunk 90-degree seam smooth normal must bisect ground and wall");
          ++matchedSeamVerts;
          }
        }
      }
    require(matchedSeamVerts == 2u, "both shared cross-chunk seam vertices must be matched");
  }

  // 5. Step 3.2 watertight micro-tessellation contract: exact integer proof across ALL 512 (e01,e12,e20) in [1..8]^3.
  {
    require(std::abs(Displacement::targetPx() - Displacement::DefaultTargetPx) < 1e-6f,
            "default displacement targetPx must match 1.75 px");
    Displacement::setTargetPx(2.0f);
    require(std::abs(Displacement::targetPx() - 2.0f) < 1e-6f, "displacement targetPx override must apply");
    Displacement::setTargetPx(0.1f);
    require(std::abs(Displacement::targetPx() - Displacement::MinTargetPx) < 1e-6f, "targetPx must clamp low");
    Displacement::setTargetPx(std::nullopt);

    // Common denominator LCM(1..8) = 840 -> exact integer barycentric coordinates (u, v) in [0..840].
    constexpr int64_t Den = 840;
    struct BaryI {
      int64_t u, v;
      bool operator<(const BaryI& o) const { return (u != o.u) ? (u < o.u) : (v < o.v); }
      bool operator==(const BaryI& o) const = default;
      };
    auto evalBary = [](uint32_t i, uint32_t j, uint32_t n, uint32_t e01, uint32_t e12, uint32_t e20) -> BaryI {
      if(j == 0u) {
        if(i == 0u) return {0, 0};
        if(i == n)  return {Den, 0};
        const int64_t k = int64_t(Displacement::Tess::snapEdgeUp(i, e01, n));
        return {(k * Den) / int64_t(e01), 0};
        }
      if(i == 0u) {
        if(j == n) return {0, Den};
        const int64_t k = int64_t(Displacement::Tess::snapEdgeDown(j, e20, n));
        return {0, (k * Den) / int64_t(e20)};
        }
      if(i + j == n) {
        const int64_t k = int64_t(Displacement::Tess::snapEdgeUp(j, e12, n));
        const int64_t t = (k * Den) / int64_t(e12);
        return {Den - t, t};
        }
      return {(int64_t(i) * Den) / int64_t(n), (int64_t(j) * Den) / int64_t(n)};
      };

    uint32_t maxVerts = 0u, maxTris = 0u;
    for(uint32_t n = 1u; n <= 8u; ++n) {
      const uint32_t vc = Displacement::Tess::vertCount(n);
      require(vc <= 45u, "micro-tessellation vertex count must fit 64-lane workgroup (<= 45)");
      maxVerts = std::max(maxVerts, vc);
      for(uint32_t v = 0u; v < vc; ++v) {
        const auto g = Displacement::Tess::vertToGrid(v, n);
        require(g.j <= n && g.i <= n - g.j && Displacement::Tess::rowStart(g.j, n) + g.i == v,
                "vertToGrid bijection must invert rowStart exactly");
        }
      }

    for(uint32_t e01 = 1u; e01 <= 8u; ++e01) {
      for(uint32_t e12 = 1u; e12 <= 8u; ++e12) {
        for(uint32_t e20 = 1u; e20 <= 8u; ++e20) {
          const uint32_t n  = std::max({e01, e12, e20});
          const uint32_t mc = Displacement::Tess::microTriCount(n);
          require(mc <= 64u, "micro-triangle count must fit 6-bit VisBuffer microId (<= 64)");
          maxTris = std::max(maxTris, mc);

          std::map<std::pair<BaryI, BaryI>, int> dirEdges;
          int64_t sumDet = 0;
          for(uint32_t t = 0u; t < mc; ++t) {
            const auto mt = Displacement::Tess::microTriVerts(t, n);
            const auto ga = Displacement::Tess::vertToGrid(mt.a, n);
            const auto gb = Displacement::Tess::vertToGrid(mt.b, n);
            const auto gc = Displacement::Tess::vertToGrid(mt.c, n);
            const auto pa = evalBary(ga.i, ga.j, n, e01, e12, e20);
            const auto pb = evalBary(gb.i, gb.j, n, e01, e12, e20);
            const auto pc = evalBary(gc.i, gc.j, n, e01, e12, e20);
            const int64_t det = (pb.u - pa.u) * (pc.v - pa.v) - (pb.v - pa.v) * (pc.u - pa.u);
            require(det >= 0, "watertight micro-tessellation must never produce inverted/flipped micro-triangles");
            if(det == 0)
              continue;
            sumDet += det;
            ++dirEdges[{pa, pb}];
            ++dirEdges[{pb, pc}];
            ++dirEdges[{pc, pa}];
            }
          require(sumDet == Den * Den, "non-degenerate micro-triangles must partition exact unit triangle area");

          std::map<std::pair<BaryI, BaryI>, int> expectedBoundary;
          for(uint32_t k = 0u; k < e01; ++k)
            expectedBoundary[{{(int64_t(k) * Den) / int64_t(e01), 0}, {(int64_t(k + 1u) * Den) / int64_t(e01), 0}}] = 1;
          for(uint32_t k = 0u; k < e12; ++k) {
            const int64_t t0 = (int64_t(k) * Den) / int64_t(e12);
            const int64_t t1 = (int64_t(k + 1u) * Den) / int64_t(e12);
            expectedBoundary[{{Den - t0, t0}, {Den - t1, t1}}] = 1;
            }
          for(uint32_t k = 0u; k < e20; ++k)
            expectedBoundary[{{0, (int64_t(e20 - k) * Den) / int64_t(e20)}, {0, (int64_t(e20 - k - 1u) * Den) / int64_t(e20)}}] = 1;

          std::map<std::pair<BaryI, BaryI>, int> unmatched;
          for(const auto& [edge, cnt] : dirEdges) {
            require(cnt == 1, "no duplicate directed micro-edges allowed");
            const auto rev = dirEdges.find({edge.second, edge.first});
            if(rev == dirEdges.end() || rev->second == 0)
              unmatched[edge] = 1;
            }
          require(unmatched == expectedBoundary,
                  "boundary micro-edges must match exact e01/e12/e20 segments with 0 T-junctions");
          }
        }
      }
    std::cout << "displacement-microtess-table: OK (512/512 tuples watertight, maxVerts=" << maxVerts
              << ", maxMicroTris=" << maxTris << ")\n";
  }

  // Phase 3.3: Displacement (0..8 m) -> POM (8..16 m) -> Normal Map (16..20 m) seamless handoff contract.
  {
    Displacement::Params hp {};
    hp.scaleCm     = 6.f;
    hp.fadeStartCm = 800.f;
    hp.fadeEndCm   = 1600.f;
    // 1) Near zone 0..8 m: 100% displacement, 0% POM (strictly zero double-relief).
    for(float d = 0.f; d <= 800.f; d += 50.f) {
      const auto w = Displacement::handoffWeights(d, hp);
      require(std::abs(w.disp - 1.f) < 1e-6f && w.pom == 0.f,
              "0..8 m near zone must run 100% geometric displacement and 0% POM");
      }
    // 2) Crossfade zone 8..12 m: disp decreases monotonically 1 -> 0.5, pom ramps 0 -> 0.5, exact unity disp + pom == 1.
    float prevDisp = 1.f, prevPom = 0.f;
    for(float d = 800.f; d <= 1200.f; d += 10.f) {
      const auto w = Displacement::handoffWeights(d, hp);
      require(w.disp <= prevDisp + 1e-6f && w.pom >= prevPom - 1e-6f,
              "8..12 m crossfade must be strictly monotonic");
      require(std::abs((w.disp + w.pom) - 1.f) < 1e-5f,
              "8..12 m crossfade must preserve exact unity relief budget (disp + pom == 1)");
      require(std::abs(w.disp - prevDisp) < 0.03f && std::abs(w.pom - prevPom) < 0.03f,
              "8..12 m handoff must have no abrupt discontinuity");
      prevDisp = w.disp;
      prevPom  = w.pom;
      }
    // 3) Mid-to-outer zone 12..16 m: disp reaches 0 smoothly, POM stays positive and C1-continuous across 16 m.
    for(float d = 1210.f; d <= 1600.f; d += 10.f) {
      const auto w = Displacement::handoffWeights(d, hp);
      require(w.disp <= prevDisp + 1e-6f && w.pom > 0.f && std::abs(w.pom - prevPom) < 0.03f,
              "12..16 m handoff must transition smoothly without jump");
      prevDisp = w.disp;
      prevPom  = w.pom;
      }
    const auto wAt16 = Displacement::handoffWeights(1600.f, hp);
    require(wAt16.disp == 0.f && std::abs(wAt16.pom - 0.5f) < 1e-5f,
            "at 16 m displacement must reach 0 while POM carries C1-continuous mid weight 0.5");
    // 4) Outer zone 16..20 m: disp == 0, POM smoothly fades 0.5 -> 0 into normal map.
    prevPom = wAt16.pom;
    for(float d = 1610.f; d <= 2000.f; d += 10.f) {
      const auto w = Displacement::handoffWeights(d, hp);
      require(w.disp == 0.f && w.pom <= prevPom + 1e-6f && std::abs(w.pom - prevPom) < 0.03f,
              "16..20 m outer zone must smoothly fade POM into normal map");
      prevPom = w.pom;
      }
    // 5) Far zone >= 20 m: both 0 (pure normal map).
    const auto wAt22 = Displacement::handoffWeights(2200.f, hp);
    require(wAt22.disp == 0.f && wAt22.pom == 0.f, "past 20 m both displacement and POM must be 0");
    // 6) Disabled displacement params -> POM runs full near range unchanged.
    Displacement::Params hpOff {};
    const auto wOffNear = Displacement::handoffWeights(300.f, hpOff);
    require(wOffNear.disp == 0.f && std::abs(wOffNear.pom - 1.f) < 1e-5f,
            "with displacement disabled, POM must remain full strength at 3 m");
    std::cout << "displacement-pom-handoff: OK (0..8m disp, 8..16m crossfade, 16..20m POM->normal)\n";
  }

  std::cout << "displacement-smooth-normals: OK (smoothClusters=" << smoothFlagClusters
            << ", zeroOverheadClusters=" << zeroOverheadClusters
            << ", corners=" << cornersChecked
            << ", maxSeamGap=" << maxSeamGap << " cm)\n";
  }

void checkTreeRigClusterPages() {
  using namespace ClusterPages;

  // 1. validateTreeRig() acceptance & rejection contracts.
  {
    std::vector<TreeBone> empty;
    require(!validateTreeRig(empty), "empty tree rig must be rejected");

    std::vector<TreeBone> valid = {
      {{0.f,   0.f, 0.f}, InvalidIndex, {0.f, 1.f, 0.f}, 0u}, // root
      {{0.f,  60.f, 0.f}, 0u,           {0.f, 1.f, 0.f}, 1u}, // trunk
      {{0.f, 200.f, 0.f}, 1u,           {1.f, 0.f, 0.f}, 2u}, // whorl
      {{80.f, 220.f, 0.f}, 2u,          {0.f, 0.f, 1.f}, 3u}, // shoot
      };
    require(validateTreeRig(valid), "valid 4-level tree rig must pass validation");

    auto badParent = valid;
    badParent[2].parent = 2u;
    require(!validateTreeRig(badParent), "self-parent bone must be rejected");

    auto badOrder = valid;
    badOrder[1].parent = 2u;
    require(!validateTreeRig(badOrder), "non-topological parent index must be rejected");

    auto badAxis = valid;
    badAxis[2].axis = {0.f, 0.f, 0.f};
    require(!validateTreeRig(badAxis), "zero-length bone axis must be rejected");

    auto badKind = valid;
    badKind[3].kind = 4u;
    require(!validateTreeRig(badKind), "bone kind >= 4 must be rejected");
  }

  // 2. Build a 2-material spruce-like mesh (trunk + 4 whorls of boughs) with a 4-level rig
  //    and per-vertex 2-bone skinning, then prove bit-exact skin roundtrip + conservative wind spheres.
  std::vector<TreeBone> rig;
  rig.push_back({{0.f,   0.f, 0.f}, InvalidIndex, {0.f, 1.f, 0.f}, 0u}); // 0: root
  rig.push_back({{0.f,  50.f, 0.f}, 0u,           {0.f, 1.f, 0.f}, 1u}); // 1: lower trunk
  rig.push_back({{0.f, 200.f, 0.f}, 1u,           {0.f, 1.f, 0.f}, 1u}); // 2: upper trunk
  for(uint32_t w = 0; w < 4u; ++w) {
    const float ang = float(w) * (std::numbers::pi_v<float> * 0.5f);
    const float cx = std::cos(ang), cz = std::sin(ang);
    const uint32_t trunkIdx = (w < 2u) ? 1u : 2u;
    const float wy = (w < 2u) ? 160.f : 300.f;
    const uint32_t whorlIdx = uint32_t(rig.size());
    rig.push_back({{cx * 15.f, wy, cz * 15.f}, trunkIdx, {cx, 0.1f, cz}, 2u});
    rig.push_back({{cx * 95.f, wy + 10.f, cz * 95.f}, whorlIdx, {-cz, 0.2f, cx}, 3u});
    }
  require(validateTreeRig(rig), "spruce fixture rig must be valid");

  std::vector<Vertex> verts;
  std::vector<Triangle> tris;
  std::vector<Skin> skin;

  // Trunk cylinder (material 0, bark)
  constexpr uint32_t TrunkSeg = 8u, TrunkRings = 6u;
  for(uint32_t r = 0; r <= TrunkRings; ++r) {
    const float y = float(r) * 70.f;
    const float rad = 22.f * (1.f - 0.65f * float(r) / float(TrunkRings));
    const uint16_t b0 = (r < 2u) ? 0u : (r < 4u ? 1u : 2u);
    const uint16_t b1 = (r < 4u) ? 1u : 2u;
    const uint8_t  w  = uint8_t((r * 40u) % 255u);
    for(uint32_t s = 0; s < TrunkSeg; ++s) {
      const float a = 2.f * std::numbers::pi_v<float> * float(s) / float(TrunkSeg);
      const float nx = std::cos(a), nz = std::sin(a);
      verts.push_back({{nx * rad, y, nz * rad}, {nx, 0.f, nz}, {float(s) / float(TrunkSeg), y / 420.f}, 0xFFFFFFFFu});
      skin.push_back({b0, b1, w});
      }
    }
  for(uint32_t r = 0; r < TrunkRings; ++r) {
    for(uint32_t s = 0; s < TrunkSeg; ++s) {
      const uint32_t s1 = (s + 1u) % TrunkSeg;
      const uint32_t i0 = r * TrunkSeg + s;
      const uint32_t i1 = r * TrunkSeg + s1;
      const uint32_t i2 = (r + 1u) * TrunkSeg + s;
      const uint32_t i3 = (r + 1u) * TrunkSeg + s1;
      tris.push_back({{i0, i1, i2}, 0u, true});
      tris.push_back({{i1, i3, i2}, 0u, true});
      }
    }

  // Bough foliage grids (material 1, two-sided foliage)
  for(uint32_t w = 0; w < 4u; ++w) {
    const uint32_t whorlBone = 3u + w * 2u;
    const uint32_t shootBone = whorlBone + 1u;
    const float ang = float(w) * (std::numbers::pi_v<float> * 0.5f);
    const float cx = std::cos(ang), cz = std::sin(ang);
    const float sx = -cz, sz = cx;
    const float wy = (w < 2u) ? 160.f : 300.f;
    const uint32_t baseV = uint32_t(verts.size());
    constexpr uint32_t U = 6u, V = 4u;
    for(uint32_t iu = 0; iu <= U; ++iu) {
      const float fu = float(iu) / float(U);
      const float along = 18.f + fu * 150.f;
      for(uint32_t iv = 0; iv <= V; ++iv) {
        const float fv = float(iv) / float(V) - 0.5f;
        const float side = fv * 70.f;
        const float px = cx * along + sx * side;
        const float py = wy + 18.f * fu - 6.f * std::abs(fv);
        const float pz = cz * along + sz * side;
        verts.push_back({{px, py, pz}, {0.f, 1.f, 0.f}, {fu, fv + 0.5f}, 0xFF80C040u});
        skin.push_back({uint16_t(whorlBone), uint16_t(shootBone), uint8_t(std::lround(fu * 255.f))});
        }
      }
    for(uint32_t iu = 0; iu < U; ++iu) {
      for(uint32_t iv = 0; iv < V; ++iv) {
        const uint32_t i0 = baseV + iu * (V + 1u) + iv;
        const uint32_t i1 = i0 + 1u;
        const uint32_t i2 = i0 + (V + 1u);
        const uint32_t i3 = i2 + 1u;
        tris.push_back({{i0, i1, i2}, 1u, false});
        tris.push_back({{i1, i3, i2}, 1u, false});
        }
      }
    }

  std::vector<uint8_t> locks(verts.size(), 0u);
  BuildStats stats;
  const auto graph = buildFoliage(verts, tris, locks, stats, false, skin);
  require(!graph.clusters.empty() && graph.skin.size() == graph.vertices.size(),
          "buildFoliage(logical128=false) must emit 64/64 clusters and preserve skin");
  for(const auto& cl : graph.clusters)
    require(cl.triangleCount <= 64u && cl.vertexCount <= 64u, "tree paged cluster must fit 64/64 hardware limits");

  std::vector<float> vertWindPad(graph.vertices.size(), 0.f);
  float maxRigTravel = 0.f;
  for(size_t vi = 0; vi < graph.vertices.size(); ++vi) {
    const float pad = computeTreeWindTravel(rig, graph.vertices[vi].position, graph.skin[vi]);
    vertWindPad[vi] = pad;
    maxRigTravel = std::max(maxRigTravel, pad);
    }
  require(maxRigTravel > 15.f, "spruce shoot tips must have non-trivial conservative wind travel");

  BuildOptions opts {};
  opts.vertexSkin         = graph.skin;
  opts.vertexWindPadCm    = vertWindPad;
  opts.rigBones           = rig;
  opts.rigHeightCm        = 420.f;
  opts.rigMaxWindTravelCm = maxRigTravel;

  const auto asset = build(graph, opts);
  require(validate(asset), "skinned tree ClusterPages::Asset must pass validate()");
  require(asset.rigBones.size() == rig.size() && asset.rigHeightCm == 420.f,
          "ClusterPages::Asset must store tree rig bones and height");

  // Verify bit-exact skin roundtrip via decodeCluster() and decodeToGraph().
  uint32_t skinnedClusters = 0u;
  for(uint32_t pid = 0; pid < asset.pages.size(); ++pid) {
    const auto& ph = asset.pages[pid];
    std::span<const uint8_t> pageBytes(asset.pageBlob.data() + ph.blobOffset, ph.byteSize);
    for(uint32_t ci = 0; ci < ph.clusterCount; ++ci) {
      DecodedCluster dc;
      require(decodeCluster(pageBytes, ci, dc), "decodeCluster must succeed for skinned tree cluster");
      require(dc.skin.size() == dc.vertices.size(),
              "skinned tree cluster must decode full skin array");
      ++skinnedClusters;
      const auto& srcCl = graph.clusters[dc.globalClusterIndex];
      for(uint32_t v = 0; v < dc.skin.size(); ++v) {
        bool matched = false;
        for(uint32_t sv = 0; sv < srcCl.vertexCount; ++sv) {
          const uint32_t srcVi = graph.vertexIndices[srcCl.vertexOffset + sv];
          const auto& sp = graph.vertices[srcVi].position;
          const auto& dp = dc.vertices[v].position;
          const float d = std::abs(sp[0] - dp[0]) + std::abs(sp[1] - dp[1]) + std::abs(sp[2] - dp[2]);
          if(d <= asset.positionStep * 4.f && dc.skin[v] == graph.skin[srcVi]) {
            matched = true;
            break;
            }
          }
        require(matched, "decoded tree skin must match source Skin bit-for-bit");
        }
      }
    }
  require(skinnedClusters == graph.clusters.size(), "every skinned cluster must decode with skin");

  const auto decodedGraph = decodeToGraph(asset);
  require(decodedGraph.skin.size() == decodedGraph.vertices.size(),
          "decodeToGraph must restore per-vertex skin");

  // 3. Conservative wind bounding sphere proof under extreme ±TreeWindAngleLimit poses.
  auto rotatePointAround = [](const Point& p, const Point& pivot, const Point& axis, float angle) -> Point {
    const float len = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    if(len <= 1e-6f)
      return p;
    const float ax = axis[0] / len, ay = axis[1] / len, az = axis[2] / len;
    const float vx = p[0] - pivot[0], vy = p[1] - pivot[1], vz = p[2] - pivot[2];
    const float c = std::cos(angle), s = std::sin(angle);
    const float d = ax * vx + ay * vy + az * vz;
    const float cx = ay * vz - az * vy;
    const float cy = az * vx - ax * vz;
    const float cz = ax * vy - ay * vx;
    return {
      pivot[0] + vx * c + cx * s + ax * d * (1.f - c),
      pivot[1] + vy * c + cy * s + ay * d * (1.f - c),
      pivot[2] + vz * c + cz * s + az * d * (1.f - c),
      };
    };

  auto applyBoneChain = [&](Point p, uint32_t boneIdx, float signScale) -> Point {
    uint32_t chain[8];
    uint32_t n = 0u;
    for(uint32_t cur = boneIdx; cur != InvalidIndex && cur < rig.size() && n < 8u; cur = rig[cur].parent)
      chain[n++] = cur;
    for(uint32_t i = 0; i < n; ++i) {
      const auto& b = rig[chain[i]];
      const float ang = signScale * TreeWindAngleLimit[b.kind];
      if(ang != 0.f)
        p = rotatePointAround(p, b.pivot, b.axis, ang);
      }
    return p;
    };

  for(float signScale : {-1.f, 1.f}) {
    for(uint32_t pid = 0; pid < asset.pages.size(); ++pid) {
      const auto& ph = asset.pages[pid];
      std::span<const uint8_t> pageBytes(asset.pageBlob.data() + ph.blobOffset, ph.byteSize);
      for(uint32_t ci = 0; ci < ph.clusterCount; ++ci) {
        DecodedCluster dc;
        require(decodeCluster(pageBytes, ci, dc), "decodeCluster failed during wind sphere proof");
        for(size_t v = 0; v < dc.vertices.size(); ++v) {
          const Point p0 = applyBoneChain(dc.vertices[v].position, dc.skin[v].first, signScale);
          const Point p1 = applyBoneChain(dc.vertices[v].position, dc.skin[v].second, signScale);
          const float t  = float(dc.skin[v].weight) / 255.f;
          const Point dp = {
            p0[0] * t + p1[0] * (1.f - t),
            p0[1] * t + p1[1] * (1.f - t),
            p0[2] * t + p1[2] * (1.f - t),
            };
          const float distCl = std::sqrt(
            (dp[0] - dc.meta.bounds.center[0]) * (dp[0] - dc.meta.bounds.center[0]) +
            (dp[1] - dc.meta.bounds.center[1]) * (dp[1] - dc.meta.bounds.center[1]) +
            (dp[2] - dc.meta.bounds.center[2]) * (dp[2] - dc.meta.bounds.center[2]));
          require(distCl <= dc.meta.bounds.radius + 1e-2f,
                  "extreme wind-deformed vertex escaped cluster conservative wind sphere");
          const float distPg = std::sqrt(
            (dp[0] - ph.bounds.center[0]) * (dp[0] - ph.bounds.center[0]) +
            (dp[1] - ph.bounds.center[1]) * (dp[1] - ph.bounds.center[1]) +
            (dp[2] - ph.bounds.center[2]) * (dp[2] - ph.bounds.center[2]));
          require(distPg <= ph.bounds.radius + 1e-2f,
                  "extreme wind-deformed vertex escaped page conservative wind sphere");
          }
        }
      }
    }

  std::cout << "tree-rig-cluster-pages: OK (bones=" << rig.size()
            << ", clusters=" << skinnedClusters
            << ", pages=" << asset.pages.size()
            << ", maxWindTravel=" << maxRigTravel << " cm, extreme-pose bounds 100% enclosed)\n";
  }

PositionBits quantizeZeroBits(const Point& p) {
  const auto f = [](float v) { return v == 0.f ? 0u : std::bit_cast<uint32_t>(v); };
  return {f(p[0]), f(p[1]), f(p[2])};
  }

struct FastCutSummary {
  struct OpenEdge {
    PositionBits a, b;
    int          count;
    int          balance;
    bool operator==(const OpenEdge&) const = default;
    };
  std::vector<PositionBits> sortedPositions;
  std::vector<OpenEdge>     openEdges;
  };

FastCutSummary summarizeCutFast(const Graph& graph, const std::vector<uint32_t>& cut) {
  struct DirectedEdge {
    PositionBits a, b;
    int8_t       dir;
    };
  size_t totalTris = 0;
  for(const uint32_t cid : cut)
    totalTris += graph.clusters[cid].triangleCount;

  std::vector<PositionBits> positions;
  positions.reserve(totalTris * 3);
  std::vector<DirectedEdge> edges;
  edges.reserve(totalTris * 3);

  for(const uint32_t cid : cut) {
    const auto& cl = graph.clusters[cid];
    for(uint32_t t = 0; t < cl.triangleCount; ++t) {
      const auto ids = cutTriangle(graph, cl, t);
      const std::array<PositionBits, 3> p = {
        quantizeZeroBits(graph.vertices[ids[0]].position),
        quantizeZeroBits(graph.vertices[ids[1]].position),
        quantizeZeroBits(graph.vertices[ids[2]].position),
        };
      for(size_t k = 0; k < 3; ++k) {
        positions.push_back(p[k]);
        const auto& u = p[k];
        const auto& v = p[(k + 1) % 3];
        if(u == v)
          continue;
        if(u < v)
          edges.push_back({u, v, int8_t(1)});
        else
          edges.push_back({v, u, int8_t(-1)});
        }
      }
    }

  std::sort(positions.begin(), positions.end());
  positions.erase(std::unique(positions.begin(), positions.end()), positions.end());

  std::sort(edges.begin(), edges.end(), [](const DirectedEdge& lhs, const DirectedEdge& rhs) {
    if(lhs.a != rhs.a) return lhs.a < rhs.a;
    return lhs.b < rhs.b;
    });

  FastCutSummary summary;
  summary.sortedPositions = std::move(positions);
  for(size_t i = 0; i < edges.size(); ) {
    const auto& a = edges[i].a;
    const auto& b = edges[i].b;
    int count = 0;
    int balance = 0;
    while(i < edges.size() && edges[i].a == a && edges[i].b == b) {
      ++count;
      balance += int(edges[i].dir);
      ++i;
      }
    if(!(count == 2 && balance == 0))
      summary.openEdges.push_back({a, b, count, balance});
    }
  return summary;
  }

struct GraphStructureSummary {
  std::vector<uint32_t> leaves;
  std::vector<uint32_t> tops;
  size_t                leafTriangles = 0;
  size_t                topTriangles = 0;
  uint32_t              maxLevel = 0;
  size_t                singleMaterialGroups = 0;
  size_t                mixedMaterialGroups = 0;
  };

GraphStructureSummary verifyGraphInvariants(const Graph& graph, uint32_t maxVerts, uint32_t maxTris,
                                            bool checkGroupReduction) {
  GraphStructureSummary out;
  struct GroupTriangles { size_t input = 0, output = 0; };
  std::vector<GroupTriangles> groupTris(graph.groups.size());
  std::vector<uint32_t> groupFirstMat(graph.groups.size(), NoGroup);
  std::vector<uint8_t> groupMixed(graph.groups.size(), 0u);

  for(uint32_t id = 0; id < graph.clusters.size(); ++id) {
    const auto& cluster = graph.clusters[id];
    require(cluster.vertexCount > 0 && cluster.vertexCount <= maxVerts &&
            cluster.triangleCount > 0 && cluster.triangleCount <= maxTris,
            "meshlet exceeds cluster vertex/triangle limits");
    out.maxLevel = std::max(out.maxLevel, cluster.level);
    const auto& parent = graph.groups.at(cluster.parentGroup);
    const Group own = cluster.refinedGroup == NoGroup ? Group{cluster.bounds, 0.f}
                                                      : graph.groups.at(cluster.refinedGroup);
    groupTris[cluster.parentGroup].input += cluster.triangleCount;
    if(cluster.refinedGroup != NoGroup)
      groupTris[cluster.refinedGroup].output += cluster.triangleCount;
    if(groupFirstMat[cluster.parentGroup] == NoGroup)
      groupFirstMat[cluster.parentGroup] = cluster.material;
    else if(groupFirstMat[cluster.parentGroup] != cluster.material)
      groupMixed[cluster.parentGroup] = 1u;

    require((cluster.level == 0) == (cluster.refinedGroup == NoGroup),
            "unexpected transition for meshlet level");
    require(std::isfinite(own.errorCm) && own.errorCm >= 0.f && own.errorCm <= parent.errorCm,
            "parent error failed to include the maximum child error");
    require(distance(own.bounds.center, parent.bounds.center) + own.bounds.radius <= parent.bounds.radius + 0.01f,
            "parent sphere does not contain its child's LOD sphere");
    for(uint32_t i = 0; i < cluster.vertexCount; ++i) {
      const auto& p = graph.vertices.at(graph.vertexIndices.at(cluster.vertexOffset + i)).position;
      require(distance(p, cluster.bounds.center) <= cluster.bounds.radius + 0.01f,
              "meshlet sphere misses a vertex");
      }
    if(cluster.level == 0) {
      out.leaves.push_back(id);
      out.leafTriangles += cluster.triangleCount;
      }
    if(parent.errorCm == Infinity) {
      out.tops.push_back(id);
      out.topTriangles += cluster.triangleCount;
      }
    }

  for(size_t id = 0; id < graph.groups.size(); ++id) {
    const auto [input, output] = groupTris[id];
    if(graph.groups[id].errorCm == Infinity) {
      require(output == 0, "terminal group produced a replacement");
      }
    else {
      if(checkGroupReduction)
        require(output > 0 && output * 100 <= input * 85,
                "non-terminal group exceeded 85% reduction threshold");
      if(groupMixed[id])
        ++out.mixedMaterialGroups;
      else
        ++out.singleMaterialGroups;
      }
    }
  return out;
  }

void checkMultiGroupWorldSeamParity() {
  constexpr uint32_t N = 64;
  constexpr std::array<uint32_t, 4> MatCuts = {0, 21, 43, N};
  constexpr std::array<uint32_t, 5> SeamCharts = {0, 16, 32, 48, N};

  const auto makeVertex = [](float px, float pz, size_t chart) -> Vertex {
    const float y = 80.f * std::sin(px * 0.0012f) * std::cos(pz * 0.0012f) +
                    12.f * std::sin(px * 0.008f) * std::sin(pz * 0.008f);
    const Point normal = chart >= 3 ? Point{0.f, 0.8f, 0.6f} : Point{0.f, 1.f, 0.f};
    const float u = px / (float(N) * CellCm) + (chart == 1 ? 3.f : 0.f);
    const float v = pz / (float(N) * CellCm) + (chart >= 2 ? 7.f : 0.f);
    const uint32_t color = chart >= 1 ? 0xffe0c080u : 0xffffffffu;
    return {{px, y, pz}, normal, {u, v}, color};
    };

  Fixture mesh{Model::Seams, {}, {}, {}};
  std::vector<PositionBits> pinnedPositions;
  for(size_t m = 0; m + 1 < MatCuts.size(); ++m) {
    for(size_t chart = 0; chart + 1 < SeamCharts.size(); ++chart) {
      const uint32_t x0 = MatCuts[m], x1 = MatCuts[m + 1];
      const uint32_t z0 = SeamCharts[chart], z1 = SeamCharts[chart + 1];
      const uint32_t start = uint32_t(mesh.vertices.size());
      const uint32_t stride = x1 - x0 + 1;
      for(uint32_t z = z0; z <= z1; ++z) {
        for(uint32_t x = x0; x <= x1; ++x) {
          const auto vert = makeVertex(float(x) * CellCm, float(z) * CellCm, chart);
          const bool isPin = (x > 0 && x < N && z > 0 && z < N) &&
                             (((x % 12 == 6) && (z % 12 == 6)) || (x == 21 && z == 24) || (x == 43 && z == 40));
          mesh.vertices.push_back(vert);
          mesh.boundary.push_back(uint8_t(isPin));
          if(isPin)
            pinnedPositions.push_back(quantizeZeroBits(vert.position));
          }
        }
      for(uint32_t z = z0; z < z1; ++z) {
        for(uint32_t x = x0; x < x1; ++x) {
          const uint32_t a = start + (z - z0) * stride + (x - x0);
          addQuad(mesh, a, a + stride, a + stride + 1, a + 1, uint32_t(m));
          }
        }
      }
    }
  std::sort(pinnedPositions.begin(), pinnedPositions.end());
  pinnedPositions.erase(std::unique(pinnedPositions.begin(), pinnedPositions.end()), pinnedPositions.end());

  const auto graph = build(mesh.vertices, mesh.triangles, mesh.boundary);
  const auto repeat = build(mesh.vertices, mesh.triangles, mesh.boundary);
  require(identicalBytes(graph.vertices, repeat.vertices) &&
          identicalBytes(graph.vertexIndices, repeat.vertexIndices) &&
          identicalBytes(graph.indices, repeat.indices) &&
          identicalBytes(graph.clusters, repeat.clusters) &&
          identicalBytes(graph.groups, repeat.groups),
          "multi-group world seam graph is not byte-deterministic");

  const auto info = verifyGraphInvariants(graph, MaxVertices, MaxTriangles, true);
  require(info.maxLevel >= 2, "multi-group world seam fixture must reach at least 3 DAG levels");
  require(graph.groups.size() >= 10, "multi-group world seam fixture must produce >= 10 DAG groups");
  require(info.singleMaterialGroups > 0 && info.mixedMaterialGroups > 0,
          "multi-group world seam fixture must exercise both single-material and mixed-material groups");
  require(info.leafTriangles == mesh.triangles.size() && info.topTriangles * 4 <= info.leafTriangles,
          "multi-group world seam fixture must simplify to <= 25% triangles at top");

  const View view{{-1200.f, 1600.f, -1200.f}, 1080.f, 1.6f};
  require(selectCut(graph, view, 0.f) == info.leaves, "zero threshold must select L0");
  require(selectCut(graph, view, Infinity) == info.tops, "infinite threshold must select branch tops");

  std::vector<float> finiteThresholds;
  for(const auto& group : graph.groups) {
    const float projected = projectError(group, view);
    if(std::isfinite(projected) && projected > 0.f)
      finiteThresholds.push_back(projected);
    }
  std::sort(finiteThresholds.begin(), finiteThresholds.end());
  require(finiteThresholds.size() >= 4, "multi-group world seam fixture must produce finite transition thresholds");

  std::vector<std::vector<uint32_t>> cuts;
  cuts.push_back(info.leaves);
  cuts.push_back(selectCut(graph, view, finiteThresholds[finiteThresholds.size() / 4]));
  cuts.push_back(selectCut(graph, view, finiteThresholds[finiteThresholds.size() / 2]));
  cuts.push_back(selectCut(graph, view, finiteThresholds[(finiteThresholds.size() * 3) / 4]));
  cuts.push_back(info.tops);

  const auto l0Summary = summarizeCutFast(graph, info.leaves);
  require(l0Summary.openEdges.size() == size_t(N) * 4,
          "multi-group world seam L0 must have exact outer perimeter open edges");

  for(const auto& cut : cuts) {
    const auto summary = summarizeCutFast(graph, cut);
    require(summary.openEdges == l0Summary.openEdges,
            "multi-group world seam cut introduced an interior crack or altered open boundary");
    for(const auto& pin : pinnedPositions)
      require(std::binary_search(summary.sortedPositions.begin(), summary.sortedPositions.end(), pin),
              "multi-group world seam cut dropped a pinned interior boundary vertex");
    for(const uint32_t cid : cut) {
      const auto& cl = graph.clusters[cid];
      for(uint32_t t = 0; t < cl.triangleCount; ++t) {
        const auto ids = cutTriangle(graph, cl, t);
        const auto& a = graph.vertices[ids[0]];
        const auto& b = graph.vertices[ids[1]];
        const auto& c = graph.vertices[ids[2]];
        const float minZ = std::min({a.position[2], b.position[2], c.position[2]});
        const float maxZ = std::max({a.position[2], b.position[2], c.position[2]});
        size_t chart = 0;
        if(minZ < maxZ) {
          const float midZ = 0.5f * (minZ + maxZ);
          chart = size_t(midZ >= float(SeamCharts[1]) * CellCm) +
                  size_t(midZ >= float(SeamCharts[2]) * CellCm) +
                  size_t(midZ >= float(SeamCharts[3]) * CellCm);
          }
        else {
          chart = size_t(a.color != 0xffffffffu) +
                  size_t(a.uv[1] >= 3.5f) +
                  size_t(a.normal[1] < 0.9f);
          }
        for(const auto* v : {&a, &b, &c}) {
          const auto& p = v->position;
          require(p[2] >= float(SeamCharts[chart]) * CellCm && p[2] <= float(SeamCharts[chart + 1]) * CellCm,
                  "multi-group world seam triangle crossed an attribute chart seam");
          const auto expected = makeVertex(p[0], p[2], chart);
          require(v->uv == expected.uv && v->normal == expected.normal && v->color == expected.color,
                  "multi-group world seam triangle lost UV, normal or color across a chart seam");
          }
        }
      }
    }

  std::cout << "multi-group-world-seam: OK (" << info.leafTriangles << " -> " << info.topTriangles
            << " tris, groups=" << graph.groups.size() << ", levels=" << info.maxLevel + 1
            << ", singleGroups=" << info.singleMaterialGroups << ", mixedGroups=" << info.mixedMaterialGroups << ")\n";
  }

void checkMultiGroupFoliage64Parity() {
  constexpr uint32_t Boughs = 4;
  constexpr uint32_t GridU = 22, GridV = 22;
  constexpr uint32_t Stride = GridV + 1;

  std::vector<Vertex> vertices;
  std::vector<Triangle> triangles;
  std::vector<uint8_t> boundary;
  std::vector<Skin> skin;
  std::vector<PositionBits> lockedPositions;
  std::vector<std::array<uint32_t, 3>> barkTris;

  for(uint32_t b = 0; b < Boughs; ++b) {
    const uint32_t baseV = uint32_t(vertices.size());
    const float baseAngle = float(b) * (std::numbers::pi_v<float> * 0.5f);
    for(uint32_t iu = 0; iu <= GridU; ++iu) {
      const float fu = float(iu) / float(GridU);
      const float rad = 60.f + fu * 360.f;
      for(uint32_t iv = 0; iv <= GridV; ++iv) {
        const float fv = float(iv) / float(GridV) - 0.5f;
        const float theta = baseAngle + fv * 1.0f;
        const float px = rad * std::cos(theta);
        const float pz = rad * std::sin(theta);
        const float py = 180.f + 40.f * fu - 35.f * fu * fu - 25.f * fv * fv;
        vertices.push_back({{px, py, pz}, {0.f, 1.f, 0.f}, {fu + float(b) * 2.f, fv + 0.5f}, 0xFF80C040u});
        skin.push_back({uint16_t(b), uint16_t(b + 1u), uint8_t((iu * 11u + iv) % 256u)});
        const bool isCenterPin = (iu == GridU / 2 && iv == GridV / 2);
        boundary.push_back(uint8_t(isCenterPin));
        if(isCenterPin)
          lockedPositions.push_back(quantizeZeroBits({px, py, pz}));
        }
      }
    for(uint32_t iu = 0; iu < GridU; ++iu) {
      for(uint32_t iv = 0; iv < GridV; ++iv) {
        const uint32_t a = baseV + iu * Stride + iv;
        triangles.push_back({{a, a + 1, a + Stride + 1}, 0u, false});
        triangles.push_back({{a, a + Stride + 1, a + Stride}, 0u, false});
        }
      }
    // Locked bark triangle sharing two anchor vertices with the bough root.
    const uint32_t anchor0 = baseV + GridV / 2;
    const uint32_t anchor1 = anchor0 + 1;
    const uint32_t trunkV = uint32_t(vertices.size());
    const Point trunkPos = {0.f, 60.f + float(b) * 20.f, 0.f};
    vertices.push_back({trunkPos, {0.f, 1.f, 0.f}, {9.f + float(b), 0.f}, 0xFF604020u});
    skin.push_back({0u, 1u, 255u});
    boundary.push_back(0u);
    triangles.push_back({{anchor0, anchor1, trunkV}, 1u, true});
    barkTris.push_back({anchor0, anchor1, trunkV});
    lockedPositions.push_back(quantizeZeroBits(vertices[anchor0].position));
    lockedPositions.push_back(quantizeZeroBits(vertices[anchor1].position));
    lockedPositions.push_back(quantizeZeroBits(trunkPos));
    }
  std::sort(lockedPositions.begin(), lockedPositions.end());
  lockedPositions.erase(std::unique(lockedPositions.begin(), lockedPositions.end()), lockedPositions.end());

  BuildStats stats, repeatStats;
  const auto graph = buildFoliage(vertices, triangles, boundary, stats, false, skin);
  const auto repeat = buildFoliage(vertices, triangles, boundary, repeatStats, false, skin);
  require(identicalBytes(graph.vertices, repeat.vertices) &&
          identicalBytes(graph.vertexIndices, repeat.vertexIndices) &&
          identicalBytes(graph.indices, repeat.indices) &&
          identicalBytes(graph.clusters, repeat.clusters) &&
          identicalBytes(graph.groups, repeat.groups) &&
          identicalBytes(graph.skin, repeat.skin) &&
          identicalBytes(stats.dilationCm, repeatStats.dilationCm),
          "multi-group Foliage64 graph is not byte-deterministic");

  const auto info = verifyGraphInvariants(graph, MaxVertices, MaxTriangles, true);
  require(info.maxLevel >= 2, "multi-group Foliage64 must reach >= 3 DAG levels");
  require(graph.groups.size() >= 4, "multi-group Foliage64 must produce >= 4 DAG groups");
  require(info.leafTriangles == triangles.size() && info.topTriangles < info.leafTriangles,
          "multi-group Foliage64 did not simplify");

  require(stats.dilationCm.size() == graph.groups.size() &&
          std::ranges::any_of(stats.dilationCm, [](float amount) { return amount > 0.f; }),
          "multi-group Foliage64 free borders did not dilate");
  for(size_t g = 0; g < graph.groups.size(); ++g)
    require(graph.groups[g].errorCm >= stats.dilationCm[g],
            "multi-group Foliage64 transition error omits dilation");

  require(graph.vertices.size() > vertices.size(), "multi-group Foliage64 did not append dilated vertices");
  require(graph.skin.size() == graph.vertices.size(), "multi-group Foliage64 dilated vertices lost skin");
  for(size_t i = 0; i < vertices.size(); ++i)
    require(graph.vertices[i].position == vertices[i].position &&
            graph.vertices[i].color == vertices[i].color &&
            graph.skin[i] == skin[i],
            "multi-group Foliage64 modified input vertex or skin");
  for(size_t i = vertices.size(); i < graph.vertices.size(); ++i) {
    const auto source = std::ranges::find(vertices, graph.vertices[i].uv, &Vertex::uv);
    require(source != vertices.end() && graph.skin[i] == skin[size_t(source - vertices.begin())],
            "multi-group Foliage64 dilated vertex changed joint weights");
    }

  const View view{{-1000.f, 900.f, -1000.f}, 1080.f, 1.6f};
  require(selectCut(graph, view, 0.f) == info.leaves, "Foliage64 zero threshold must select L0");
  require(selectCut(graph, view, Infinity) == info.tops, "Foliage64 infinite threshold must select branch tops");

  std::vector<float> finiteThresholds;
  for(const auto& group : graph.groups) {
    const float projected = projectError(group, view);
    if(std::isfinite(projected) && projected > 0.f)
      finiteThresholds.push_back(projected);
    }
  std::sort(finiteThresholds.begin(), finiteThresholds.end());
  require(!finiteThresholds.empty(), "Foliage64 must produce finite transition thresholds");

  std::vector<std::vector<uint32_t>> cuts = {
    info.leaves,
    selectCut(graph, view, finiteThresholds[finiteThresholds.size() / 2]),
    info.tops,
    };
  for(const auto& cut : cuts) {
    size_t barkSeen = 0;
    std::vector<PositionBits> cutPositions;
    for(const uint32_t cid : cut) {
      const auto& cl = graph.clusters[cid];
      if(cl.material == 1u) {
        require(cl.level == 0u, "Foliage64 simplified a locked bark cluster above L0");
        barkSeen += cl.triangleCount;
        }
      for(uint32_t t = 0; t < cl.triangleCount; ++t) {
        const auto ids = cutTriangle(graph, cl, t);
        for(const uint32_t vid : ids)
          cutPositions.push_back(quantizeZeroBits(graph.vertices[vid].position));
        }
      }
    require(barkSeen == barkTris.size(), "Foliage64 cut lost a locked bark triangle");
    std::sort(cutPositions.begin(), cutPositions.end());
    cutPositions.erase(std::unique(cutPositions.begin(), cutPositions.end()), cutPositions.end());
    for(const auto& pos : lockedPositions)
      require(std::binary_search(cutPositions.begin(), cutPositions.end(), pos),
              "Foliage64 cut lost a locked bark/interior anchor position");
    }

  std::cout << "multi-group-foliage64: OK (" << info.leafTriangles << " -> " << info.topTriangles
            << " tris, groups=" << graph.groups.size() << ", levels=" << info.maxLevel + 1
            << ", dilatedVerts=" << (graph.vertices.size() - vertices.size()) << ")\n";
  }

void checkMultiGroupScaling() {
  constexpr uint32_t N = 240;
  constexpr float Cell = 100.f;

  std::vector<Vertex> vertices;
  vertices.reserve(size_t(N + 1) * (N + 1));
  std::vector<uint8_t> boundary;
  boundary.reserve(size_t(N + 1) * (N + 1));
  std::vector<PositionBits> pinnedPositions;

  for(uint32_t z = 0; z <= N; ++z) {
    for(uint32_t x = 0; x <= N; ++x) {
      const float fx = float(x) * Cell;
      const float fz = float(z) * Cell;
      const float fy = 140.f * std::sin(fx * 0.0005f) * std::cos(fz * 0.0005f) +
                       18.f * std::sin(fx * 0.004f) * std::sin(fz * 0.004f);
      vertices.push_back({{fx, fy, fz}, {0.f, 1.f, 0.f}, {fx / (float(N) * Cell), fz / (float(N) * Cell)}, 0xFFFFFFFFu});
      const bool isPin = (x > 0 && x < N && z > 0 && z < N) &&
                         (((x % 24 == 12) && (z % 24 == 12)) || (x == 120 && z == 120));
      boundary.push_back(uint8_t(isPin));
      if(isPin)
        pinnedPositions.push_back(quantizeZeroBits({fx, fy, fz}));
      }
    }
  std::sort(pinnedPositions.begin(), pinnedPositions.end());
  pinnedPositions.erase(std::unique(pinnedPositions.begin(), pinnedPositions.end()), pinnedPositions.end());

  std::vector<Triangle> triangles;
  triangles.reserve(size_t(N) * N * 2);
  for(uint32_t z = 0; z < N; ++z) {
    for(uint32_t x = 0; x < N; ++x) {
      const uint32_t a = z * (N + 1) + x;
      const uint32_t b = a + (N + 1);
      const uint32_t c = b + 1;
      const uint32_t d = a + 1;
      const uint32_t mat = x < (N / 2) ? 0u : 1u;
      triangles.push_back({{a, b, c}, mat, false});
      triangles.push_back({{a, c, d}, mat, false});
      }
    }

  const auto graph = build(vertices, triangles, boundary);
  const auto info = verifyGraphInvariants(graph, MaxVertices, MaxTriangles, true);
  require(graph.groups.size() >= 200, "multi-group scaling mesh must produce >= 200 DAG groups");
  require(info.maxLevel >= 3, "multi-group scaling mesh must reach >= 4 DAG levels");
  require(info.leafTriangles == triangles.size() && info.topTriangles * 4 <= info.leafTriangles,
          "multi-group scaling mesh must simplify to <= 25% triangles at top");

  const View view{{-2500.f, 3200.f, -2500.f}, 1080.f, 1.6f};
  std::vector<float> finiteThresholds;
  for(const auto& group : graph.groups) {
    const float projected = projectError(group, view);
    if(std::isfinite(projected) && projected > 0.f)
      finiteThresholds.push_back(projected);
    }
  std::sort(finiteThresholds.begin(), finiteThresholds.end());
  require(!finiteThresholds.empty(), "multi-group scaling mesh must produce finite transition thresholds");

  const std::vector<std::vector<uint32_t>> cuts = {
    info.leaves,
    selectCut(graph, view, finiteThresholds[finiteThresholds.size() / 2]),
    info.tops,
    };
  const auto l0Summary = summarizeCutFast(graph, info.leaves);
  require(l0Summary.openEdges.size() == size_t(N) * 4,
          "multi-group scaling L0 must have exact outer perimeter open edges");

  for(const auto& cut : cuts) {
    const auto summary = summarizeCutFast(graph, cut);
    require(summary.openEdges == l0Summary.openEdges,
            "multi-group scaling cut introduced an interior crack or altered open boundary");
    for(const auto& pin : pinnedPositions)
      require(std::binary_search(summary.sortedPositions.begin(), summary.sortedPositions.end(), pin),
              "multi-group scaling cut dropped a pinned interior boundary vertex");
    }

  std::cout << "multi-group-scaling: OK (" << info.leafTriangles << " -> " << info.topTriangles
            << " tris, groups=" << graph.groups.size() << ", levels=" << info.maxLevel + 1 << ")\n";
  }

void checkClusterPagesMultiPageAndOversizedGroups() {
  using namespace ClusterPages;

  constexpr uint32_t NumBranches        = 14u;
  constexpr uint32_t TermPerBranch      = 10u;
  constexpr uint32_t L2PerBranch        = 8u;
  constexpr uint32_t L1PerSubGroup      = 4u;
  constexpr uint32_t L0PerSubGroup      = 4u;
  constexpr uint32_t OversizedClusters  = 120u;
  constexpr uint32_t OversizedTermCount = 2u;
  constexpr uint32_t GridW              = 9u;
  constexpr uint32_t GridH              = 5u; // 45 vertices <= MaxVertices (64), 64 tris <= MaxTriangles (64)

  Graph graph;
  const auto appendPatchCluster = [&](const Point& origin, uint32_t level, uint32_t material,
                                      uint32_t refinedGroup, uint32_t parentGroup, uint32_t salt) {
    const uint32_t baseVert = uint32_t(graph.vertices.size());
    const uint32_t vertOff  = uint32_t(graph.vertexIndices.size());
    const uint32_t idxOff   = uint32_t(graph.indices.size());

    for(uint32_t iz = 0u; iz < GridH; ++iz) {
      for(uint32_t ix = 0u; ix < GridW; ++ix) {
        const float px = origin[0] + float(ix);
        const float py = origin[1] + 0.125f * float((ix + iz + salt) & 3u);
        const float pz = origin[2] + float(iz);
        const float u  = float(ix) * 0.125f;
        const float v  = float(iz) * 0.125f;
        const uint8_t r = uint8_t((ix * 29u + iz * 53u + salt * 7u) & 0xFFu);
        const uint8_t g = uint8_t((ix * 17u + iz * 71u + salt * 11u) & 0xFFu);
        const uint8_t b = uint8_t((ix * 13u + iz * 97u + salt * 19u) & 0xFFu);
        const uint8_t a = uint8_t((ix * 31u + iz * 61u + salt * 3u) & 0xFFu);
        const uint32_t color =
          uint32_t(r) | (uint32_t(g) << 8u) | (uint32_t(b) << 16u) | (uint32_t(a) << 24u);
        graph.vertices.push_back({{px, py, pz}, {0.f, 1.f, 0.f}, {u, v}, color});
        graph.vertexIndices.push_back(baseVert + iz * GridW + ix);
        }
      }
    for(uint32_t iz = 0u; iz + 1u < GridH; ++iz) {
      for(uint32_t ix = 0u; ix + 1u < GridW; ++ix) {
        const uint8_t i0 = uint8_t(iz * GridW + ix);
        const uint8_t i1 = uint8_t(i0 + 1u);
        const uint8_t i2 = uint8_t(i0 + GridW);
        const uint8_t i3 = uint8_t(i2 + 1u);
        graph.indices.push_back(i0);
        graph.indices.push_back(i2);
        graph.indices.push_back(i1);
        graph.indices.push_back(i1);
        graph.indices.push_back(i2);
        graph.indices.push_back(i3);
        }
      }

    Cluster cl {};
    cl.bounds        = {{origin[0] + 4.f, origin[1] + 0.1875f, origin[2] + 2.f}, 5.f};
    cl.level         = level;
    cl.material      = material;
    cl.refinedGroup  = refinedGroup;
    cl.parentGroup   = parentGroup;
    cl.vertexOffset  = vertOff;
    cl.indexOffset   = idxOff;
    cl.vertexCount   = GridW * GridH;
    cl.triangleCount = (GridW - 1u) * (GridH - 1u) * 2u;
    graph.clusters.push_back(cl);
    };

  for(uint32_t b = 0u; b < NumBranches; ++b) {
    const Point bc      = {float(b) * 1000.f, 0.f, 0.f};
    const Point centerA = {bc[0] - 60.f, 0.f, 0.f};
    const Point centerB = {bc[0] + 60.f, 0.f, 0.f};

    const uint32_t gTerm = uint32_t(graph.groups.size());
    graph.groups.push_back({{bc, 400.f}, Infinity});
    const uint32_t gL2 = uint32_t(graph.groups.size());
    graph.groups.push_back({{bc, 300.f}, 120.f});
    const uint32_t gL1A = uint32_t(graph.groups.size());
    graph.groups.push_back({{centerA, 150.f}, 40.f});
    const uint32_t gL1B = uint32_t(graph.groups.size());
    graph.groups.push_back({{centerB, 150.f}, 30.f});
    const uint32_t gL0A = uint32_t(graph.groups.size());
    graph.groups.push_back({{centerA, 80.f}, 10.f});
    const uint32_t gL0B = uint32_t(graph.groups.size());
    graph.groups.push_back({{centerB, 80.f}, 8.f});

    for(uint32_t k = 0u; k < TermPerBranch; ++k) {
      appendPatchCluster({bc[0] - 50.f + float(k) * 10.f, 0.f, -20.f},
                         3u, b & 1u, gL2, gTerm, b * 31u + k);
      }
    for(uint32_t k = 0u; k < L2PerBranch; ++k) {
      const uint32_t refG = (k < 4u) ? gL1A : gL1B;
      const float xOff = (k < 4u) ? (centerA[0] - 20.f + float(k) * 10.f)
                                  : (centerB[0] - 20.f + float(k - 4u) * 10.f);
      appendPatchCluster({xOff, 0.f, 0.f}, 2u, b & 1u, refG, gL2, b * 37u + k);
      }
    for(uint32_t k = 0u; k < L1PerSubGroup; ++k) {
      appendPatchCluster({centerA[0] - 20.f + float(k) * 10.f, 0.f, 10.f},
                         1u, 0u, gL0A, gL1A, b * 41u + k);
      appendPatchCluster({centerB[0] - 20.f + float(k) * 10.f, 0.f, 10.f},
                         1u, 1u, gL0B, gL1B, b * 43u + k);
      }
    for(uint32_t k = 0u; k < L0PerSubGroup; ++k) {
      appendPatchCluster({centerA[0] - 20.f + float(k) * 10.f, 0.f, 20.f},
                         0u, 0u, NoGroup, gL0A, b * 47u + k);
      appendPatchCluster({centerB[0] - 20.f + float(k) * 10.f, 0.f, 20.f},
                         0u, 1u, NoGroup, gL0B, b * 53u + k);
      }
    }

  const Point ovCenter = {float(NumBranches) * 1000.f, 0.f, 0.f};
  const uint32_t gTermOv = uint32_t(graph.groups.size());
  graph.groups.push_back({{ovCenter, 400.f}, Infinity});
  const uint32_t oversizedGroup = uint32_t(graph.groups.size());
  graph.groups.push_back({{ovCenter, 250.f}, 50.f});
  for(uint32_t k = 0u; k < OversizedTermCount; ++k) {
    appendPatchCluster({ovCenter[0] + float(k) * 12.f, 0.f, -20.f},
                       1u, 0u, oversizedGroup, gTermOv, 700u + k);
    }
  for(uint32_t k = 0u; k < OversizedClusters; ++k) {
    const float ox = ovCenter[0] - 60.f + float(k % 12u) * 10.f;
    const float oz = -50.f + float(k / 12u) * 10.f;
    appendPatchCluster({ox, 0.f, oz}, 0u, k & 1u, NoGroup, oversizedGroup, 800u + k);
    }

  const auto graphSummary = verifyGraphInvariants(graph, MaxVertices, MaxTriangles, false);
  require(graphSummary.maxLevel == 3u, "synthetic multi-page graph must span 4 LOD levels (0..3)");

  const BuildOptions opts{
    .minPositionStep   = DefaultWorldPositionStep,
    .minUvStep         = MinUvStep,
    .fixedPositionStep = true,
    };
  const auto asset  = build(graph, opts);
  const auto asset2 = build(graph, opts);

  require(validate(asset), "multi-page + oversized-group ClusterPages::Asset must validate");
  require(digest64(asset) == digest64(asset2) && asset.pageBlob == asset2.pageBlob,
          "multi-page + oversized-group ClusterPages::build must be deterministic");
  require(asset.rootPageCount >= 3u,
          "multi-page terminal roots + oversized-group split must produce rootPageCount >= 3");
  require(asset.pages.size() >= size_t(asset.rootPageCount) + 3u,
          "multi-page streaming levels must produce at least 3 streaming pages");

  std::set<uint32_t> terminalRootPages;
  std::set<uint32_t> oversizedPages;
  std::vector<std::set<uint32_t>> pagesForGroup(graph.groups.size());
  std::vector<uint32_t> clusterToPage(asset.clusterCount, InvalidIndex);

  for(uint32_t pid = 0u; pid < uint32_t(asset.pages.size()); ++pid) {
    const auto& ph = asset.pages[pid];
    require(ph.byteSize <= PageSizeBytes && (ph.byteSize % PageAlignBytes) == 0u,
            "page byteSize must be <= PageSizeBytes and 16-byte aligned");
    const bool expectRoot = pid < asset.rootPageCount;
    require(ph.isRoot() == expectRoot,
            "root pages must precede streaming pages and carry PageFlagRoot");

    std::span<const uint8_t> pageBytes(asset.pageBlob.data() + ph.blobOffset, ph.byteSize);
    for(uint32_t ci = 0u; ci < ph.clusterCount; ++ci) {
      DecodedCluster dc;
      require(decodeCluster(pageBytes, ci, dc), "decodeCluster failed on multi-page + oversized asset");
      require(dc.globalClusterIndex < asset.clusterCount, "globalClusterIndex out of range");
      clusterToPage[dc.globalClusterIndex] = pid;
      const uint32_t pg = dc.meta.parentGroup;
      pagesForGroup[pg].insert(pid);
      if(std::isinf(graph.groups[pg].errorCm))
        terminalRootPages.insert(pid);
      else if(pg == oversizedGroup)
        oversizedPages.insert(pid);
      }
    }

  require(terminalRootPages.size() >= 2u,
          "terminal root clusters must span >= 2 root pages prior to oversized-group split");
  require(oversizedPages.size() >= 2u,
          "oversized streaming group must split across >= 2 root pages");
  for(uint32_t pid : oversizedPages) {
    require(pid < asset.rootPageCount,
            "every cluster of an oversized group must reside in a root page");
    }
  for(uint32_t g = 0u; g < uint32_t(graph.groups.size()); ++g) {
    if(std::isinf(graph.groups[g].errorCm) || g == oversizedGroup)
      continue;
    require(asset.groupChildPage[g] >= asset.rootPageCount &&
            asset.groupChildPage[g] < uint32_t(asset.pages.size()),
            "non-oversized streaming group must map to a valid streaming page");
    require(pagesForGroup[g].size() == 1u && *pagesForGroup[g].begin() == asset.groupChildPage[g],
            "non-oversized streaming group must be packed atomically in a single streaming page");
    }

  const auto decodedGraph = decodeToGraph(asset);
  require(decodedGraph.clusters.size() == graph.clusters.size(),
          "decodeToGraph must preserve cluster count on multi-page + oversized asset");
  for(size_t ci = 0u; ci < graph.clusters.size(); ++ci) {
    const auto& src = graph.clusters[ci];
    const auto& dst = decodedGraph.clusters[ci];
    require(src.vertexCount == dst.vertexCount && src.triangleCount == dst.triangleCount &&
            src.level == dst.level && src.material == dst.material &&
            src.refinedGroup == dst.refinedGroup && src.parentGroup == dst.parentGroup,
            "decoded multi-page cluster metadata mismatch");
    for(uint32_t t = 0u; t < src.triangleCount; ++t) {
      bool matched = false;
      for(uint32_t rot = 0u; rot < 3u; ++rot) {
        bool ok = true;
        for(uint32_t vtxK = 0u; vtxK < 3u; ++vtxK) {
          const uint8_t si = graph.indices[src.indexOffset + t * 3u + vtxK];
          const uint8_t di = decodedGraph.indices[dst.indexOffset + t * 3u + ((vtxK + rot) % 3u)];
          const auto& sv = graph.vertices[graph.vertexIndices[src.vertexOffset + si]];
          const auto& dv = decodedGraph.vertices[decodedGraph.vertexIndices[dst.vertexOffset + di]];
          if(sv.color != dv.color ||
             std::abs(sv.position[0] - dv.position[0]) > asset.positionStep * 0.5001f ||
             std::abs(sv.position[1] - dv.position[1]) > asset.positionStep * 0.5001f ||
             std::abs(sv.position[2] - dv.position[2]) > asset.positionStep * 0.5001f ||
             std::abs(sv.uv[0] - dv.uv[0]) > MinUvStep * 0.5001f ||
             std::abs(sv.uv[1] - dv.uv[1]) > MinUvStep * 0.5001f) {
            ok = false;
            break;
            }
          }
        if(ok) {
          matched = true;
          break;
          }
        }
      require(matched, "decoded multi-page triangle must preserve winding, color, position and UV");
      }
    }

  const std::array<View, 3> views = {{
    {{0.f, 500.f, -2000.f}, 1440.f, 1.73f},
    {{6500.f, 1200.f, 2500.f}, 1080.f, 1.50f},
    {{14000.f, 300.f, -800.f}, 1440.f, 1.73f, {0.f, 0.f, 1.f}, 900.f, 100.f},
    }};
  const std::array<float, 5> thresholds = {0.f, 3.f, 15.f, 50.f, Infinity};
  uint64_t totalPruned = 0u;
  for(const auto& view : views) {
    for(const float t : thresholds) {
      const auto expectedCut = ClusterLod::selectCut(graph, view, t);
      BvhCutStats st {};
      const auto bvhCut = selectCutBvh(asset, view, t, {}, nullptr, &st);
      require(bvhCut == expectedCut,
              "selectCutBvh diverged from ClusterLod::selectCut on multi-page + oversized graph");
      totalPruned += st.nodesPruned;
      }
    }
  require(totalPruned > 0u, "4-way BVH traversal must prune subtrees on multi-page + oversized graph");

  std::vector<uint8_t> resident(asset.pages.size(), 0u);
  for(uint32_t p = 0u; p < asset.rootPageCount; ++p)
    resident[p] = 1u;
  const View closeView{{3500.f, 200.f, -600.f}, 1440.f, 1.73f};
  bool completedStreaming = false;
  for(size_t step = 0u; step <= asset.pages.size(); ++step) {
    std::vector<uint32_t> requests;
    const auto cut = selectCutBvh(asset, closeView, 1.f, resident, &requests);
    require(!cut.empty(), "multi-page partial-residency cut must never be empty");
    for(uint32_t cid : cut) {
      require(cid < clusterToPage.size() && clusterToPage[cid] < resident.size() &&
              resident[clusterToPage[cid]] != 0u,
              "partial-residency cut emitted a cluster from a non-resident page");
      }
    if(requests.empty()) {
      require(cut == ClusterLod::selectCut(graph, closeView, 1.f),
              "fully streamed multi-page cut must match ClusterLod::selectCut");
      completedStreaming = true;
      break;
      }
    bool installed = false;
    for(uint32_t pid : requests) {
      if(resident[pid] != 0u)
        continue;
      require(pid >= asset.rootPageCount, "streaming request must never target a root page");
      const auto& ph = asset.pages[pid];
      bool depsOk = true;
      for(uint32_t d = 0u; d < ph.depCount; ++d) {
        if(resident[asset.pageDeps[ph.depOffset + d]] == 0u) {
          depsOk = false;
          break;
          }
        }
      if(depsOk) {
        resident[pid] = 1u;
        installed = true;
        break;
        }
      }
    require(installed, "streaming feedback must include at least one dependency-ready page");
    }
  require(completedStreaming, "partial-residency streaming loop must reach full view residency");

  std::cout << "cluster-pages-multipage-oversized: OK (pages=" << asset.pages.size()
            << ", root=" << asset.rootPageCount << ", termRoots=" << terminalRootPages.size()
            << ", oversizedRoots=" << oversizedPages.size() << ", clusters=" << asset.clusterCount << ")\n";
  }

void checkSmoothNormalAccumulatorHashAndSeams() {
  using namespace ClusterPages;

  const auto normalizeVec = [](const Point& v) -> Point {
    const double len = std::sqrt(double(v[0]) * double(v[0]) +
                                 double(v[1]) * double(v[1]) +
                                 double(v[2]) * double(v[2]));
    if(len > 1e-12)
      return {float(double(v[0]) / len), float(double(v[1]) / len), float(double(v[2]) / len)};
    return {0.f, 1.f, 0.f};
    };

  const auto assertNormalNear = [&](const Point& actual, const Point& expected, float eps, const char* msg) {
    const float dotVal = actual[0] * expected[0] + actual[1] * expected[1] + actual[2] * expected[2];
    const float len = std::sqrt(actual[0] * actual[0] + actual[1] * actual[1] + actual[2] * actual[2]);
    require(std::abs(len - 1.f) < 1e-4f && dotVal >= 1.f - eps, msg);
    };

  SmoothNormalAccumulator acc(DefaultWorldPositionStep);
  SmoothNormalAccumulator accCopy(DefaultWorldPositionStep);
  const auto feedTri = [&](const Point& p0, const Point& p1, const Point& p2,
                           const Point& n0, const Point& n1, const Point& n2, bool isL0) {
    acc.addTriangle(p0, p1, p2, n0, n1, n2, isL0);
    accCopy.addTriangle(p0, p1, p2, n0, n1, n2, isL0);
    };

  constexpr uint32_t SameCount  = 4500u;
  constexpr uint32_t MixedCount = 4000u;
  constexpr uint32_t NonL0Count = 128u;

  std::vector<std::pair<Point, Point>> sameExpected;
  sameExpected.reserve(SameCount);
  for(uint32_t i = 0u; i < SameCount; ++i) {
    const float sign = (i & 1u) != 0u ? -1.f : 1.f;
    const float x = sign * (1000.f + float(i) * 10.f);
    const float y = (i % 3u == 0u) ? -25.f : 25.f;
    const float z = 100.f;
    const Point p0 = {x, y, z};
    const Point n = normalizeVec({
      std::sin(float(i) * 0.13f),
      0.7f + 0.25f * std::cos(float(i) * 0.07f),
      std::cos(float(i) * 0.19f),
      });
    feedTri(p0, {x + 1.f, y, z}, {x, y + 1.f, z}, n, n, n, true);
    feedTri(p0, {x, y, z + 1.f}, {x + 1.f, y, z + 1.f}, n, n, n, true);
    sameExpected.emplace_back(p0, n);
    }

  std::vector<std::pair<Point, Point>> mixedExpected;
  mixedExpected.reserve(MixedCount);
  for(uint32_t j = 0u; j < MixedCount; ++j) {
    const float sign = (j & 1u) != 0u ? -1.f : 1.f;
    const float x = sign * (1000.f + float(j) * 10.f);
    const float y = (j % 3u == 0u) ? -50.f : 50.f;
    const float z = 300.f;
    const Point p0 = {x, y, z};
    const Point nA = {0.f, 1.f, 0.f};
    const Point nB = normalizeVec({float(j % 5u) + 1.f, 0.f, 1.f});
    feedTri(p0, {x + 1.f, y, z}, {x, y + 1.f, z}, nA, nA, nA, true);
    feedTri(p0, {x + 1.f, y, z}, {x + 1.f, y + 1.f, z}, nB, nB, nB, true);
    const Point expN = normalizeVec({2.f * nA[0] + nB[0], 2.f * nA[1] + nB[1], 2.f * nA[2] + nB[2]});
    mixedExpected.emplace_back(p0, expN);
    }

  // -0.f vs +0.f equivalence.
  const Point pNegZero = {-0.f, -0.f, -0.f};
  const Point pPosZero = {+0.f, +0.f, +0.f};
  const Point nZero = {0.f, 0.f, 1.f};
  feedTri(pNegZero, {1.f, 0.f, -0.f}, {-0.f, 0.f, 1.f}, nZero, nZero, nZero, true);

  // Extreme coordinates inside int32_t lattice range (step = 0.125f).
  const Point pExtPos = {2.0e8f, -1.8e8f, 1.5e8f};
  const Point nExtPos = normalizeVec({1.f, 2.f, 3.f});
  feedTri(pExtPos, {pExtPos[0] + 100.f, pExtPos[1], pExtPos[2]},
          {pExtPos[0], pExtPos[1] + 100.f, pExtPos[2]}, nExtPos, nExtPos, nExtPos, true);

  const Point pExtNeg = {-2.0e8f, 1.8e8f, -1.5e8f};
  const Point nExtNeg = normalizeVec({-2.f, 1.f, -3.f});
  feedTri(pExtNeg, {pExtNeg[0] + 100.f, pExtNeg[1], pExtNeg[2]},
          {pExtNeg[0], pExtNeg[1] + 100.f, pExtNeg[2]}, nExtNeg, nExtNeg, nExtNeg, true);

  // Regression check for firstOct == 0u handled cleanly via hasFirst.
  const Point pOctZero = {0.f, 0.f, -500.f};
  const Point nOctZero = {-1e-7f, -1e-7f, -1.f};
  const Point nOctMix  = {0.f, 1.f, 0.f};
  feedTri(pOctZero, {1.f, 0.f, -500.f}, {0.f, 1.f, -500.f}, nOctZero, nOctZero, nOctZero, true);
  feedTri(pOctZero, {1.f, 0.f, -500.f}, {1.f, 1.f, -500.f}, nOctMix, nOctMix, nOctMix, true);
  const Point expOctZero = normalizeVec({0.f, 1.f, -2.f});

  // L0 vs non-L0 seam priority: shared quantized border vertex must resolve to L0 normal only.
  const Point pSeam          = {500.f, 0.f, 500.f};
  const Point pSeamPerturbed = {500.03f, -0.02f, 500.04f};
  const Point nSeamExp       = normalizeVec({0.f, 1.f, 1.f});
  feedTri(pSeam, {501.f, 0.f, 500.f}, {500.f, 1.f, 500.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, true);
  feedTri(pSeam, {501.f, 0.f, 500.f}, {500.f, 0.f, 501.f}, {0.f, 0.f, 1.f}, {0.f, 0.f, 1.f}, {0.f, 0.f, 1.f}, true);
  feedTri(pSeamPerturbed, {501.03f, -0.02f, 500.04f}, {500.03f, 0.98f, 500.04f},
          {1.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, false);

  // Non-L0-only positions (also grows nonL0Accum across multiple rehashes).
  std::vector<Point> nonL0Positions;
  nonL0Positions.reserve(NonL0Count);
  const Point expNonL0 = normalizeVec({1.f, 2.f, 0.f});
  for(uint32_t k = 0u; k < NonL0Count; ++k) {
    const float x = -500.f - float(k) * 10.f;
    const Point p = {x, 25.f, -500.f};
    feedTri(p, {x + 1.f, 25.f, -500.f}, {x, 26.f, -500.f},
            {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 1.f, 0.f}, false);
    feedTri(p, {x + 1.f, 25.f, -500.f}, {x + 1.f, 26.f, -500.f},
            {1.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, false);
    nonL0Positions.push_back(p);
    }

  // Exercise move-construction and move-assignment parity.
  SmoothNormalAccumulator accMoved(std::move(acc));
  SmoothNormalAccumulator accFinal(DefaultWorldPositionStep);
  accFinal = std::move(accMoved);

  const Point dummyFallback = {0.f, -1.f, 0.f};
  for(const auto& [p, expN] : sameExpected) {
    const Point rA = accFinal.resolve(p, dummyFallback);
    const Point rB = accCopy.resolve(p, dummyFallback);
    assertNormalNear(rA, expN, 1e-5f, "same-normal hash entry resolved incorrectly after rehash");
    require(rA == rB, "SmoothNormalAccumulator resolve must be bit-deterministic across identical streams");
    }
  for(const auto& [p, expN] : mixedExpected) {
    const Point rA = accFinal.resolve(p, dummyFallback);
    const Point rB = accCopy.resolve(p, dummyFallback);
    assertNormalNear(rA, expN, 1e-5f, "angle-weighted mixed-normal hash entry resolved incorrectly after rehash");
    require(rA == rB, "SmoothNormalAccumulator mixed-normal resolve must be bit-deterministic");
    }

  require(accFinal.resolve(pPosZero, dummyFallback) == nZero &&
          accFinal.resolve(pPosZero, dummyFallback) == accCopy.resolve(pPosZero, dummyFallback),
          "-0.f and +0.f must map to the identical quantized position slot");
  assertNormalNear(accFinal.resolve(pExtPos, dummyFallback), nExtPos, 1e-5f,
                   "extreme positive quantized coordinate resolved incorrectly");
  assertNormalNear(accFinal.resolve(pExtNeg, dummyFallback), nExtNeg, 1e-5f,
                   "extreme negative quantized coordinate resolved incorrectly");
  require(accFinal.resolve(pExtPos, dummyFallback) == accCopy.resolve(pExtPos, dummyFallback) &&
          accFinal.resolve(pExtNeg, dummyFallback) == accCopy.resolve(pExtNeg, dummyFallback),
          "extreme coordinates must resolve bit-deterministically");

  assertNormalNear(accFinal.resolve(pOctZero, dummyFallback), expOctZero, 1e-5f,
                   "firstOct == 0u position must still detect distinct subsequent normals via hasFirst");
  assertNormalNear(accFinal.resolve(pSeam, {1.f, 0.f, 0.f}), nSeamExp, 1e-5f,
                   "L0 normal must take priority over non-L0 at shared seam positions");
  assertNormalNear(accFinal.resolve(pSeamPerturbed, {1.f, 0.f, 0.f}), nSeamExp, 1e-5f,
                   "perturbed quantized seam position must resolve to L0 normal");
  require(accFinal.resolve(pSeam, {1.f, 0.f, 0.f}) == accCopy.resolve(pSeam, {1.f, 0.f, 0.f}),
          "L0/non-L0 seam resolve must be bit-deterministic");

  for(const auto& p : nonL0Positions) {
    const Point rA = accFinal.resolve(p, dummyFallback);
    const Point rB = accCopy.resolve(p, dummyFallback);
    assertNormalNear(rA, expNonL0, 1e-5f, "non-L0-only position resolved incorrectly");
    require(rA == rB, "non-L0-only resolve must be bit-deterministic");
    }

  const Point pUnvisited = {9999.f, -9999.f, 9999.f};
  assertNormalNear(accFinal.resolve(pUnvisited, {3.f, 4.f, 0.f}), {0.6f, 0.8f, 0.f}, 1e-5f,
                   "unvisited position must normalize fallbackNormal");
  const Point zeroFbResolved = accFinal.resolve(pUnvisited, {0.f, 0.f, 0.f});
  require((zeroFbResolved == Point{0.f, 1.f, 0.f}),
          "unvisited position with zero fallbackNormal must return {0, 1, 0}");

  std::cout << "smooth-normal-accumulator-hash-seams: OK (same=" << SameCount
            << ", mixed=" << MixedCount << ", nonL0=" << NonL0Count << ")\n";
  }

}

int main() {
  try {
    const View view{{0,0,0},800.f,1.5f};
    require(std::abs(projectError({{{0,0,1500},100.f},5.f},view)-5.f/1400.f*600.f)<0.00001f,
            "pixel projection is missing the sphere, perspective or screen-height factor");
    require(projectError({{{0,0,1500},100.f},5.f},View{{0,0,0},800.f,-1.5f})==
            projectError({{{0,0,1500},100.f},5.f},view),
            "negative vertical projection must use its absolute value");
    require(projectError({{{0,0,0},100.f},5.f},view)==3000.f,"pixel projection is missing the near-distance clamp");
    const View guarded{{0,0,0},800.f,1.5f,{0,0,1},1500.f,50.f};
    require(std::isinf(projectError({{{3000,0,1300},150.f},5.f},guarded)) &&
            std::isinf(projectError({{{3000,0,1700},150.f},5.f},guarded)),
            "a transition sphere touching either side of the far clip band must refine");
    require(projectError({{{3000,0,1300},149.f},5.f},guarded)==projectError({{{3000,0,1300},149.f},5.f},view),
            "a transition sphere outside the far clip band must keep its projected error");
    checkOpenBoundaryRejection();
    checkLockedPositionRejection();
    checkFoldCoverage();
    checkLockedCard();
    checkMixedMaterialWedge();
    checkDisappearingMaterial();
    checkAccumulatedContourDrift();
    checkFoliageDilation();
    checkDoubleSidedCrossChunkContact();
    checkIntraChunkNonManifoldEdge();
    checkTwoChunkNonManifoldContact();
    checkProxyCut();
    checkClusterPages();
    checkClusterPageLru();
    checkDisplacementSmoothNormalsAndBounds();
    checkTreeRigClusterPages();
    checkClusterPagesMultiPageAndOversizedGroups();
    checkSmoothNormalAccumulatorHashAndSeams();
    checkMultiGroupWorldSeamParity();
    checkMultiGroupFoliage64Parity();
    checkMultiGroupScaling();
    const float nearError = attributeErrorWithDetachedFace(1024.f);
    const float farError = attributeErrorWithDetachedFace(8192.f);
    require(std::abs(nearError-farError)<=nearError*0.01f,"attribute error changed with the group's extent");
    size_t mixedCuts = 0;
    const std::array models = {Model::Flat,Model::Hill,Model::Seams,Model::Overhang,Model::FinishedBranch};
    const std::array names = {"flat","hill","material and attribute seams","overhang","finished branch contact"};
    for(size_t i=0; i<models.size(); ++i) {
      std::cout << names[i] << ": ";
      try {
        mixedCuts += checkFixture(models[i]);
        }
      catch(const std::exception& error) {
        throw std::runtime_error(std::string(names[i])+": "+error.what());
        }
      }
    require(mixedCuts>0,"camera samples did not exercise any mixed cut");
    }
  catch(const std::exception& error) {
    std::cerr << "cluster LOD: " << error.what() << '\n';
    return 1;
    }
  return 0;
  }
