#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "physics_contract_common.h"
#include "asset/fromzenkit.h"
#include "graphics/bounds.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "physics/collisionworld.h"
#include "physics/elementalfield.h"
#include "physics/physicmeshshape.h"
#include "physics/physicvbo.h"
#include "physics/terrainqueries.h"
#include "worldchunkcookedsource.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastSphereVsTriangles.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <zenkit/ModelHierarchy.hh>
#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <thread>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace PhysicsContract {
  struct SpherePrecisionCollector final : JPH::CastShapeCollector {
    void AddHit(const JPH::ShapeCastResult& result) override {
      if(!hasHit || result.mFraction<hit.mFraction) {
        hit = result;
        hasHit = true;
        }
      }
    JPH::ShapeCastResult hit;
    bool hasHit = false;
    };

  SpherePrecisionCollector castSphereTriangle(const std::array<JPH::Vec3,3>& triangle,
                                              JPH::Vec3Arg start, JPH::Vec3Arg direction,
                                              float radius, const JPH::ShapeCastSettings& settings,
                                              JPH::Vec3Arg scale = JPH::Vec3::sOne(),
                                              JPH::Mat44Arg transform = JPH::Mat44::sIdentity(),
                                              float cutoff = 1.f+FLT_EPSILON) {
    JPH::SphereShape sphere(radius);
    const JPH::ShapeCast cast(&sphere,JPH::Vec3::sOne(),JPH::Mat44::sTranslation(start),direction);
    SpherePrecisionCollector collector;
    collector.ResetEarlyOutFraction(cutoff);
    JPH::CastSphereVsTriangles query(cast,settings,scale,transform,JPH::SubShapeIDCreator(),collector);
    query.Cast(triangle[0],triangle[1],triangle[2],0b111,JPH::SubShapeID());
    return collector;
    }

  void testSphereQueryPrecision() {
    JPH::ShapeCastSettings defaults;
    defaults.SetBackFaceMode(JPH::EBackFaceMode::CollideWithBackFaces);
    defaults.mActiveEdgeMode = JPH::EActiveEdgeMode::CollideWithAll;
    require(!defaults.mUsePreciseSphereTriangleCast,"native sphere triangle precision must remain an explicit opt-in");
    auto disabled = defaults;
    disabled.mUsePreciseSphereTriangleCast = false;
    auto precise = defaults;
    precise.mUsePreciseSphereTriangleCast = true;

    // Query 2179, with the actual decoded child-local input. The complete segment
    // misses this triangle by 2.54 mm beyond the 5 cm sphere radius. Float products
    // make the edge quadratic discriminant positive; the precise query rejects it.
    const std::array<JPH::Vec3,3> separatedEdge = {
      JPH::Vec3(-39.3174744f,-4.08496571f,15.2057877f),
      JPH::Vec3(-39.835434f,-2.79672146f,16.8955078f),
      JPH::Vec3(-38.9809036f,-3.76561832f,15.1747742f)
      };
    const JPH::Vec3 edgeStart(61.133728f,1.71995163f,12.8343124f);
    const JPH::Vec3 edgeDirection(-217.075928f,-11.5681381f,5.39838409f);
    const auto nativeEdge = castSphereTriangle(separatedEdge,edgeStart,edgeDirection,.049999997f,defaults);
    const auto explicitNativeEdge = castSphereTriangle(separatedEdge,edgeStart,edgeDirection,.049999997f,disabled);
    require(nativeEdge.hasHit && explicitNativeEdge.hasHit,
            "default native edge behavior must remain available to callers without the precision opt-in");
    require(nativeEdge.hit.mFraction==explicitNativeEdge.hit.mFraction &&
            nativeEdge.hit.mContactPointOn2==explicitNativeEdge.hit.mContactPointOn2 &&
            nativeEdge.hit.mPenetrationAxis==explicitNativeEdge.hit.mPenetrationAxis,
            "default and explicitly disabled precision must preserve the full native edge result");
    require(!castSphereTriangle(separatedEdge,edgeStart,edgeDirection,.049999997f,precise).hasHit,
            "a sphere segment separated from an edge must reject a rounded false discriminant");

    // Query 37252 is a very narrow face. Float Gram products report an interior
    // point while the entire segment is 60.5 cm beyond the one-meter radius.
    const std::array<JPH::Vec3,3> separatedThinFace = {
      JPH::Vec3(.549634933f,3.00050545f,64.0834045f),
      JPH::Vec3(1.74020004f,3.00050545f,59.6401825f),
      JPH::Vec3(3.03430557f,3.00050545f,54.8105469f)
      };
    const JPH::Vec3 thinStart(1.00256348f,17.6009464f,56.1907692f);
    const JPH::Vec3 thinDirection(0,-20.4721184f,0);
    require(castSphereTriangle(separatedThinFace,thinStart,thinDirection,1.f,defaults).hasHit,
            "default precision must preserve the native narrow-face result");
    require(!castSphereTriangle(separatedThinFace,thinStart,thinDirection,1.f,precise).hasHit,
            "a sphere cast outside a narrow face must reject rounded interior barycentrics");

    const std::array<JPH::Vec3,3> triangle = {
      JPH::Vec3(0,0,0),JPH::Vec3(0,0,2),JPH::Vec3(2,0,0)
      };
    const auto edge = castSphereTriangle(triangle,{-.25f,2,1},{0,-4,0},.5f,precise);
    require(edge.hasHit,"precise casts must retain a genuine edge contact");
    requireNear(edge.hit.mFraction,(2.f-std::sqrt(.5f*.5f-.25f*.25f))/4.f,0.000001f,
                "edge entry fraction must match the sphere cross section");
    const auto tangent = castSphereTriangle(triangle,{-.5f,2,1},{0,-4,0},.5f,precise);
    require(tangent.hasHit,"precise casts must retain exact edge tangencies");
    requireNear(tangent.hit.mFraction,.5f,0.000001f,"tangent contact must lie at the triangle plane");
    require(!castSphereTriangle(triangle,{-std::nextafter(.5f,1.f),2,1},{0,-4,0},.5f,precise).hasHit,
            "one representable step beyond the tangent must miss");
    const auto vertex = castSphereTriangle(triangle,{-.25f,2,-.25f},{0,-4,0},.5f,precise);
    require(vertex.hasHit,"precise casts must retain a genuine vertex contact");
    requireNear(vertex.hit.mFraction,(2.f-std::sqrt(.5f*.5f-2.f*.25f*.25f))/4.f,0.000001f,
                "vertex entry fraction must match the sphere cross section");

    // The game's sweep collector accepts fractions strictly below one.
    require(!castSphereTriangle(triangle,{.5f,2,.5f},{0,-1.5f,0},.5f,precise,
                               JPH::Vec3::sOne(),JPH::Mat44::sIdentity(),1.f).hasHit,
            "the precise query must respect an exclusive endpoint cutoff");
    const auto beforeEnd = castSphereTriangle(triangle,{.5f,2,.5f},{0,-1.5001f,0},.5f,precise,
                                              JPH::Vec3::sOne(),JPH::Mat44::sIdentity(),1.f);
    require(beforeEnd.hasHit && beforeEnd.hit.mFraction<1.f,
            "a real contact immediately before the endpoint must survive");
    require(!castSphereTriangle(triangle,{.5f,2,.5f},{0,-1.4999f,0},.5f,precise,
                               JPH::Vec3::sOne(),JPH::Mat44::sIdentity(),1.f).hasHit,
            "a contact beyond the segment endpoint must miss");

    const auto transform = JPH::Mat44::sRotationTranslation(
        JPH::Quat::sRotation(JPH::Vec3::sAxisY(),.5f*JPH::JPH_PI),JPH::Vec3(10,20,-30));
    const auto mirrored = castSphereTriangle(triangle,{-1,2,1.5f},{0,-4,0},.25f,precise,
                                             JPH::Vec3(-2,.5f,3),transform);
    require(mirrored.hasHit,"precise sphere queries must retain contacts with mirrored nonuniform meshes");
    requireNear(mirrored.hit.mFraction,.4375f,.000001f,"mesh scale must preserve the plane entry fraction");
    requireNear(mirrored.hit.mContactPointOn2.GetX(),11.5f,.00001f,"converted contact must preserve rotated world X");
    requireNear(mirrored.hit.mContactPointOn2.GetY(),20.f,.00001f,"converted contact must preserve world Y");
    requireNear(mirrored.hit.mContactPointOn2.GetZ(),-29.f,.00001f,"converted contact must preserve rotated world Z");
    }

  void testSourceTerrainNormals() {
    // Original terrain faces from the slope traversal.
    const JPH::Vec3 fixtures[][3] = {
      { {88.6986008f,5.17765617f,121.866676f},
        {91.4136581f,2.34256101f,112.210762f},
        {86.9217529f,5.54688644f,119.338539f} }, // original source triangle 243603
      { {86.9217529f,5.54688644f,119.338539f},
        {83.5601044f,7.12607956f,127.19075f},
        {88.6986008f,5.17765617f,121.866676f} }, // original source triangle 243690
      { {83.5601044f,7.12607956f,127.19075f},
        {86.9217529f,5.54688644f,119.338539f},
        {81.0413666f,7.49531031f,124.353905f} }, // original source triangle 243717
      { {86.9217529f,5.54688644f,119.338539f},
        {91.4136581f,2.34256101f,112.210762f},
        {86.245079f,5.06495762f,118.298805f} }, // original source triangle 243511
      { {80.3646851f,7.01338053f,123.314186f},
        {86.9217529f,5.54688644f,119.338539f},
        {86.245079f,5.06495762f,118.298805f} }, // original source triangle 243513
      { {86.245079f,3.88401794f,118.298828f},
        {79.8359985f,4.35840225f,123.528473f},
        {80.3646851f,5.83244085f,123.314186f} }, // original source triangle 50088
      { {79.8359985f,4.35840225f,123.528473f},
        {86.245079f,3.88401794f,118.298828f},
        {83.1608734f,3.53122926f,116.41391f} }, // original source triangle 243510
      { {86.9217529f,5.54688644f,119.338539f},
        {80.3646851f,7.01338053f,123.314186f},
        {81.0413666f,7.49531031f,124.353905f} }, // original source triangle 243512
      { {79.8359985f,4.35840225f,123.528473f},
        {83.1608734f,3.53122926f,116.41391f},
        {78.0155869f,3.55711174f,116.974243f} }, // original source triangle 243504
      { {83.1608734f,3.53122926f,116.41391f},
        {83.4825745f,3.9189806f,108.036804f},
        {78.0155869f,3.55711174f,116.974243f} }, // original source triangle 243502
      { {78.0155869f,3.55711174f,116.974243f},
        {72.7686081f,1.26712513f,120.608086f},
        {72.7628021f,4.55114794f,122.417816f} }, // original source triangle 50059
      { {72.7628021f,4.55114794f,122.417816f},
        {79.8359985f,4.35840225f,123.528473f},
        {78.0155869f,3.55711174f,116.974243f} }, // original source triangle 243531
      };
    const std::vector<uint32_t> indices = {0,2,1}; // addIndex preserves Gothic winding by swapping 1/2.
    for(const auto& fixture:fixtures) {
      const std::vector<JPH::Vec3> vertices(fixture,fixture+3);
      PhysicVbo mesh(&vertices);
      mesh.addIndex(indices,0,3,asset::MaterialGroup::STONE);
      JPH::Vec3 normal;
      require(mesh.rayTriangleNormal(0,normal),"source terrain normal must be finite and nonzero");
      const JPH::DVec3 v0(fixture[0]);
      const auto expected = (JPH::DVec3(fixture[1])-v0).Cross(JPH::DVec3(fixture[2])-v0).Normalized();
      for(JPH::uint axis=0;axis<3;++axis)
        requireNear(normal[axis],float(expected[axis]),1.e-6f,
                    "terrain slope and winding must match the uncompressed source plane");
      require(!mesh.rayTriangleNormal(1,normal),"invalid source triangle must retain the native normal");
      }

    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<JPH::Vec3> invalid[] = {
      {{0,0,0},{0,0,0},{0,0,0}},
      {{0,0,0},{1,1,1},{2,2,2}},
      {{0,0,0},{1e-20f,0,0},{0,1e-20f,0}},
      {{0,0,0},{3e38f,0,0},{0,3e38f,0}},
      {{0,0,0},{inf,0,0},{0,1,0}},
      {{0,0,0},{nan,0,0},{0,1,0}},
      };
    for(const auto& vertices:invalid) {
      PhysicVbo mesh(&vertices);
      mesh.addIndex(indices,0,3,asset::MaterialGroup::STONE);
      JPH::Vec3 normal(7,8,9);
      require(!mesh.rayTriangleNormal(0,normal),"unusable source planes must retain native output");
      require(normal==JPH::Vec3(7,8,9),"invalid source normal must not overwrite native output");
      }
    }

  void testTerrainRayNormalScope() {
    const std::vector<JPH::Vec3> vertices = {
      {88.6986008f,5.17765617f,121.866676f},
      {91.4136581f,2.34256101f,112.210762f},
      {86.9217529f,5.54688644f,119.338539f},
      };
    const std::vector<uint32_t> indices = {0,2,1};
    PhysicVbo mesh(&vertices);
    mesh.addIndex(indices,0,3,asset::MaterialGroup::STONE);
    CollisionWorld world;
    auto landscape = world.addCollisionBody(mesh.shape(),at(0,0,0),.75f,
                                            DynamicWorld::C_Landscape,false,false,&mesh);
    auto object = world.addCollisionBody(mesh.shape(),at(0,0,0),.75f,
                                         DynamicWorld::C_Object,false,false,&mesh);
    const auto from = CollisionWorld::toCentimeters(JPH::Vec3(87.7866058f,7.30819273f,120.217987f));
    const auto to = CollisionWorld::toCentimeters(JPH::Vec3(87.7866058f,2.80819273f,120.217987f));
    const auto closest = world.rayCast(from,to,landscapeMask);
    JPH::Vec3 expected;
    require(mesh.rayTriangleNormal(0,expected),"terrain scope fixture must have a valid source normal");
    require(closest.hasHit && closest.body==landscape.get(),"identity terrain ray must hit its source face");
    const float normal[] = {closest.normal.x,closest.normal.y,closest.normal.z};
    for(JPH::uint axis=0;axis<3;++axis)
      require(std::bit_cast<uint32_t>(normal[axis])==std::bit_cast<uint32_t>(expected[axis]),
              "closest identity terrain ray must export the source plane normal");
    std::vector<CollisionWorld::QueryResult> all;
    world.rayCast(from,to,landscapeMask,false,&all);
    const auto objectHit = world.rayCast(from,to,objectMask);
    require(all.size()==1 && objectHit.hasHit && objectHit.body==object.get(),
            "native all-hit and object controls must hit the same geometry");
    const float native[] = {all[0].normal.x,all[0].normal.y,all[0].normal.z};
    const float objectNormal[] = {objectHit.normal.x,objectHit.normal.y,objectHit.normal.z};
    for(size_t axis=0;axis<3;++axis)
      require(std::bit_cast<uint32_t>(native[axis])==std::bit_cast<uint32_t>(objectNormal[axis]),
              "all-hit terrain and object queries must retain native normals");
    }

  void testMeshRayEdges() {
    CollisionWorld world;
    JPH::TriangleList triangles;
    triangles.emplace_back(JPH::Vec3(0,0,0),JPH::Vec3(0,0,1),JPH::Vec3(1,0,0));
    // This anchor admits the ray through the body's broad phase without hitting it.
    triangles.emplace_back(JPH::Vec3(-2,0,2),JPH::Vec3(-2,0,3),JPH::Vec3(-1,0,2));
    for(int i=1;i<=14;++i) {
      const float offset = float(i)*2.f;
      triangles.emplace_back(JPH::Vec3(offset,0,offset),JPH::Vec3(offset,0,offset+1),
                             JPH::Vec3(offset+1,0,offset));
      }
    JPH::MeshShapeSettings meshSettings(triangles);
    meshSettings.mMaxTrianglesPerLeaf = 1;
    const auto mesh = meshSettings.Create();
    require(!mesh.HasError(),"mesh ray edge test must construct its 16-leaf BVH");
    auto body = world.addCollisionBody(mesh.Get(),at(0,0,0),.75f,DynamicWorld::C_Landscape);

    // The target leaf has x >= 0; this point lies just outside that triangle with
    // one barycentric weight -5e-5. Both the edge test and BVH traversal need tolerance.
    const JPH::RayCast ray(JPH::Vec3(-5.0e-5f,1,.5f),JPH::Vec3(0,-2,0));
    const auto planePoint = ray.GetPointOnRay(.5f);
    JPH::Vec3 boundsMin, boundsMax;
    body->getAabb(boundsMin,boundsMax);
    require(JPH::AABox(boundsMin,boundsMax).Contains(planePoint),
            "anchor geometry must put the edge ray inside the overall body bounds");

    JPH::RayCastSettings exactSettings;
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> exact;
    mesh.Get()->CastRay(ray,exactSettings,JPH::SubShapeIDCreator(),exact);
    require(!exact.HadHit(),"native default mesh rays must retain the exact triangle edge test");

    JPH::RayCastSettings tolerantSettings;
    tolerantSettings.mTriangleEdgeTolerance = 1.0e-4f;
    JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> tolerant;
    mesh.Get()->CastRay(ray,tolerantSettings,JPH::SubShapeIDCreator(),tolerant);
    require(tolerant.HadHit(),"mesh edge tolerance must reach triangles beyond their BVH leaf bounds");
    requireNear(tolerant.mHit.mFraction,.5f,.000001f,"tolerant native mesh ray must hit the triangle plane");

    const auto gameHit = world.rayCast(CollisionWorld::toCentimeters(ray.mOrigin),
                                     CollisionWorld::toCentimeters(ray.GetPointOnRay(1)),landscapeMask);
    require(gameHit.hasHit && gameHit.body==body.get(),
            "game mesh rays must cover small gaps at triangle seams");
    requireNear(gameHit.point.y,0,.001f,"tolerant game mesh ray must report the triangle plane");
    require(!world.rayCast({-.02f,100,50},{-.02f,-100,50},landscapeMask).hasHit,
            "game mesh edge tolerance must reject points beyond its barycentric allowance");
    {
      const std::vector<JPH::Vec3> vertices={{-12,0,-9},{-12,0,9},{12,0,9},{12,0,-9}};
      PhysicVbo source(&vertices);
      source.addIndex({0,2,1},0,3,asset::MaterialGroup::WOOD,"first-large-face");
      source.addIndex({0,3,2},0,3,asset::MaterialGroup::STONE,"second-large-face");
      const auto split=source.shape(true);
      require(split!=nullptr && source.shape()->GetStats().mNumTriangles==2,
              "static subdivision must leave the original query and furniture mesh unchanged");
      require(source.triangleCount()==2 && source.vertexCount()==4,
              "static subdivision must preserve exact source vertices and triangle metadata");
      JPH::Shape::GetTrianglesContext context;
      split->GetTrianglesStart(context,split->GetLocalBounds(),JPH::Vec3::sZero(),
                               JPH::Quat::sIdentity(),JPH::Vec3::sOne());
      JPH::Float3 points[96];
      size_t count=0;
      float longest=0;
      for(int batch=split->GetTrianglesNext(context,32,points);batch>0;batch=split->GetTrianglesNext(context,32,points)) {
        count+=size_t(batch);
        for(int t=0;t<batch;++t) {
          JPH::Vec3 triangle[3];
          for(int v=0;v<3;++v)triangle[v]=JPH::Vec3(points[3*t+v].x,points[3*t+v].y,points[3*t+v].z);
          require((triangle[1]-triangle[0]).Cross(triangle[2]-triangle[0]).GetY()>0.f,
                  "static subdivision must preserve source face winding");
          for(int edge=0;edge<3;++edge)longest=std::max(longest,(triangle[(edge+1)%3]-triangle[edge]).Length());
          }
        }
      require(count>2 && longest<=4.0001f,"every native static collision edge must be at most four metres");
      auto support=world.addCollisionBody(split,at(0,0,0),.7f,DynamicWorld::C_Object,false,false,&source);
      const auto first=world.rayCast({-600,100,300},{-600,-100,300},objectMask);
      const auto second=world.rayCast({600,100,-300},{600,-100,-300},objectMask);
      require(first.hasHit && second.hasHit && first.body==support.get() && second.body==support.get() &&
              first.material==asset::MaterialGroup::WOOD && second.material==asset::MaterialGroup::STONE &&
              std::string(first.sector)=="first-large-face" && std::string(second.sector)=="second-large-face",
              "split collision faces must retain their original material, sector and exact ray plane");
      requireNear(first.point.y,0.f,.0001f,"split collision rays must retain the source plane");
      requireNear(second.point.y,0.f,.0001f,"split collision rays must retain the source plane");
      std::printf("Static subdivision: %zu triangles, longest edge %.6f m\n",count,double(longest));
      }
    }

  void testCoincidentMaterials() {
    CollisionWorld world;
    // Two pairs of cyclic copies from the original city mesh. Materials and
    // sectors must agree for either native hit, independent of ray direction.
    const std::vector<JPH::Vec3> vertices = {
      CollisionWorld::toMeters({6181.77686f,1425.00293f,8387.23633f}),
      CollisionWorld::toMeters({6415.78125f,1242.17615f,8519.63574f}),
      CollisionWorld::toMeters({6371.84814f,1237.50293f,8494.77344f}),
      CollisionWorld::toMeters({5791.45264f,1425.0033f,5789.07715f}),
      CollisionWorld::toMeters({5923.85352f,1242.17651f,5555.07324f}),
      CollisionWorld::toMeters({5898.98828f,1237.5033f,5599.00586f}),
      };
    const std::vector<uint32_t> wood = {2,1,0,5,4,3};
    const std::vector<uint32_t> stone = {0,2,1,3,5,4};
    PhysicVbo mesh(&vertices);
    mesh.addIndex(wood,0,wood.size(),asset::MaterialGroup::WOOD,"wood-face");
    mesh.addIndex(stone,0,stone.size(),asset::MaterialGroup::STONE,"stone-face");
    auto body = world.addCollisionBody(mesh.shape(),at(0,0,0),.75f,
                                       DynamicWorld::C_Landscape,false,false,&mesh);
    const Tempest::Vec3 from[] = {{6477.52686f,1279.26453f,7595.64355f},
                                 {3314.40405f,1255.13806f,5864.34229f}};
    const Tempest::Vec3 to[] = {{5786.84668f,1274.92175f,11801.4824f},
                               {65382.3594f,2494.34717f,376.108551f}};
    for(size_t i=0;i<2;++i) {
      require(mesh.hasRayDuplicates(uint32_t(i)) && mesh.hasRayDuplicates(uint32_t(i+2)),
              "cyclic faces must retain their original triangle IDs and duplicate groups");
      for(const auto triangle:{uint32_t(i),uint32_t(i+2)})
        require(mesh.resolveRayTriangle(triangle)==i,
                "coincident metadata must follow source segment order");
      const auto hit = world.rayCast(from[i],to[i],landscapeMask);
      require(hit.hasHit && hit.body==body.get(),"coincident material ray must hit its native mesh");
      require(hit.material==mesh.materialId(i),"game rays must resolve coincident face materials");
      require(hit.sector!=nullptr && std::string(hit.sector)==mesh.sectorName(i),
              "game rays must resolve coincident face sectors with their materials");
      }
    require(mesh.materialId(0)==asset::MaterialGroup::WOOD && mesh.materialId(2)==asset::MaterialGroup::STONE,
            "non-ray callers must retain each original triangle's material");

    PhysicVbo reversed(&vertices);
    reversed.addIndex(stone,0,stone.size(),asset::MaterialGroup::STONE,"stone-face");
    reversed.addIndex(wood,0,wood.size(),asset::MaterialGroup::WOOD,"wood-face");
    reversed.addIndex({0,1,2},0,3,asset::MaterialGroup::METAL,"back-face");
    require(reversed.materialId(reversed.resolveRayTriangle(2))==asset::MaterialGroup::STONE,
            "source order must take precedence over material type");
    require(!reversed.hasRayDuplicates(4) && reversed.resolveRayTriangle(4)==4,
            "opposite winding must keep its own ray metadata");
    }

  void testSharedRayEdge() {
    CollisionWorld world;
    // City ray 97350 hits wood just inside the shared edge. Both faces
    // are within the edge tolerance, so compare uncompressed plane depths.
    const std::vector<JPH::Vec3> vertices = {
      {652.533203f,44.7002907f,149.346542f},
      {653.475281f,44.2155151f,154.1633f},
      {652.22406f,46.061451f,149.986694f},
      {648.160217f,48.0254517f,146.484192f},
      };
    PhysicVbo mesh(&vertices);
    mesh.addIndex({0,2,1},0,3,asset::MaterialGroup::WOOD,"first-native-face");
    mesh.addIndex({2,0,3},0,3,asset::MaterialGroup::STONE,"stone-face");
    auto body = world.addCollisionBody(mesh.shape(),at(0,0,0),.75f,
                                       DynamicWorld::C_Landscape,false,false,&mesh);
    const Tempest::Vec3 from(64818.9414f,4486.26904f,15276.9766f);
    const Tempest::Vec3 to(68676.2578f,5028.1626f,12438.8008f);
    std::vector<CollisionWorld::QueryResult> all;
    const auto first = world.rayCast(from,to,landscapeMask,false,&all);
    require(all.size()==2 && first.body==body.get(),"shared-edge ray must retain both native face hits");
    require(all[0].material==asset::MaterialGroup::WOOD && all[1].material==asset::MaterialGroup::STONE &&
            all[0].fraction<all[1].fraction && first.fraction==all[0].fraction,
            "all-hit queries must preserve native fraction ordering at shared edges");
    const JPH::DVec3 origin(CollisionWorld::toMeters(from));
    const auto direction = JPH::DVec3(CollisionWorld::toMeters(to))-origin;
    const JPH::DVec3 v0(vertices[0]), v2(vertices[2]);
    const auto wood = (JPH::DVec3(vertices[1])-v0).Cross(v2-v0);
    const auto stone = (JPH::DVec3(vertices[3])-v2).Cross(v0-v2);
    const auto fraction = wood.Dot(v0-origin)/wood.Dot(direction);
    require(fraction<stone.Dot(v2-origin)/stone.Dot(direction),"wood must be the nearer source plane");
    const auto closest = world.rayCast(from,to,landscapeMask);
    require(closest.hasHit && closest.body==body.get() && closest.material==asset::MaterialGroup::WOOD,
            "closest shared-edge ray must choose the valid nearest original plane");
    require(closest.sector!=nullptr && std::string(closest.sector)=="first-native-face",
            "shared-edge correction must keep the chosen native face's metadata");
    requireNear(closest.fraction,float(fraction),1.e-7f,
                "closest mesh rays must export the chosen original plane fraction");
    const auto unit = wood.Normalized();
    requireNear(closest.normal.x,float(unit.GetX()),.000001f,"shared-edge normal x");
    requireNear(closest.normal.y,float(unit.GetY()),.000001f,"shared-edge normal y");
    requireNear(closest.normal.z,float(unit.GetZ()),.000001f,"shared-edge normal z");
    const auto point = (origin+direction*fraction)*100.;
    requireNear(closest.point.x,float(point.GetX()),.005f,"closest mesh rays must export the source-plane point x");
    requireNear(closest.point.y,float(point.GetY()),.001f,"closest mesh rays must export the source-plane point y");
    requireNear(closest.point.z,float(point.GetZ()),.005f,"closest mesh rays must export the source-plane point z");

    // A ray through the first face's interior must keep its ordinary closest hit.
    const auto center = (vertices[0]+vertices[1]+vertices[2])/3.f;
    const auto normal = (vertices[1]-vertices[0]).Cross(vertices[2]-vertices[0]).Normalized();
    const auto interior = world.rayCast(CollisionWorld::toCentimeters(center+normal),
                                       CollisionWorld::toCentimeters(center-normal),landscapeMask);
    require(interior.hasHit && interior.material==asset::MaterialGroup::WOOD,
            "interior mesh rays must retain their closest native face");

    // Spanning 250 m moves the shared edge from x=0 to x=47 micrometres
    // in the 21-bit mesh. The ray is on opposite sides before and after packing.
    const std::vector<JPH::Vec3> ridge = {
      {0,0,-1},{0,0,1},{1,1,0},{-1,1,0},{248,0,0},{249,0,0},{248,0,1},
      };
    PhysicVbo packed(&ridge);
    packed.addIndex({0,2,1},0,3,asset::MaterialGroup::WOOD,"right");
    packed.addIndex({1,3,0,4,5,6},0,6,asset::MaterialGroup::STONE,"left");
    auto seam = world.addCollisionBody(packed.shape(),at(0,0,0),.75f,
                                       DynamicWorld::C_Object,false,false,&packed);
    const Tempest::Vec3 above(.002f,100,0), below(.002f,-100,0);
    all.clear();
    const auto compressed = world.rayCast(above,below,objectMask,false,&all);
    require(all.size()==2 && compressed.material==asset::MaterialGroup::STONE,
            "compressed edge must expose the reversed hit order");
    const auto corrected = world.rayCast(above,below,objectMask);
    require(corrected.body==seam.get() && corrected.material==asset::MaterialGroup::WOOD &&
            corrected.sector!=nullptr && std::string(corrected.sector)=="right",
            "source-plane refinement must recover the right face and its sector");
    }

  void testOriginalFloorProjection() {
    CollisionWorld world;
    constexpr float height = 37.1234818f;
    const std::vector<JPH::Vec3> vertices = {
      {0,height,0},{0,height,1},{1,height,0},
      // Distant triangles widen the codec's bounds without intersecting the ray.
      {10,0,10},{11,0,10},{10,0,11},
      {10,100,10},{10,100,11},{11,100,10},
      };
    const std::vector<uint32_t> indices = {0,2,1,3,5,4,6,8,7};
    PhysicVbo mesh(&vertices);
    mesh.addIndex(indices,0,indices.size(),asset::MaterialGroup::STONE,"original-floor");
    auto body = world.addCollisionBody(mesh.shape(),at(0,0,0),.75f,
                                       DynamicWorld::C_Landscape,false,false,&mesh);
    const Tempest::Vec3 from(25,5000,25), to(25,-5000,25);
    std::vector<CollisionWorld::QueryResult> all;
    const auto native = world.rayCast(from,to,landscapeMask,false,&all);
    require(all.size()==1 && native.body==body.get(),"floor projection must retain its selected native face");
    require(std::abs(native.point.y-height*100.f)>.001f,
            "floor fixture must expose the compressed native height through the all-hit API");
    const auto closest = world.rayCast(from,to,landscapeMask);
    require(closest.hasHit && closest.body==body.get() && closest.material==asset::MaterialGroup::STONE,
            "source-plane projection must preserve the selected native body and material");
    requireNear(closest.point.y,height*100.f,.0005f,
                "interior floor rays must recover their original geometric height");
    requireNear(closest.point.x,25,.00001f,"floor projection must keep the ray's x coordinate");
    requireNear(closest.point.z,25,.00001f,"floor projection must keep the ray's z coordinate");
    requireNear(closest.normal.y,native.normal.y,0,"floor projection must preserve its native normal");
    requireNear(closest.fraction,.128765181f,.00000001f,
                "floor projection must export the fraction consistent with its original height");
    }

  void testShallowOverlapProjection() {
    CollisionWorld world;
    const Tempest::Vec3 from(71271.125f,3618.42529f,-12934.1797f);
    const Tempest::Vec3 to(66624.5391f,3618.77539f,-17199.3848f);
    // The sphere initially overlaps this small box and moves toward it, while
    // its center ray misses. The bottom projection extrapolates by about -286.
    auto body = world.addCollisionBody(new JPH::BoxShape(JPH::Vec3(.01f,.01f,.01f)),
                                       at(from.x-70,from.y,from.z+60),.75f,DynamicWorld::C_Landscape);
    const auto hit = world.raySweep(from,to,100,landscapeMask);
    require(hit.hasHit && hit.body==body.get(),"shallow initial overlap must retain its sphere hit");
    requireNear(hit.fraction,1,.000001f,"failed center ray must reset only the exported fraction");
    requireNear(hit.point.x,1399596.875f,.01f,"shallow overlap must preserve endpoint interpolation in x");
    requireNear(hit.point.y,3518.45703125f,.005f,"shallow overlap must preserve the projected bottom in y");
    requireNear(hit.point.z,1206365.625f,.01f,"shallow overlap must preserve endpoint interpolation in z");
    }

  static void testChunkTerrainFeatures() {
    // At x=0 a ramp starts level, a step rises 30 cm or a cliff drops 1.5 m.
    for(float rise:{0.f,.3f,-1.5f}) {
      const bool ramp=rise==0;
      const float end=ramp ? .3f : rise;
      // Keep the lower floor and the wall together across their concave edge.
      // Cut on the upper plateau, or at the foot of the ramp.
      std::vector<JPH::Vec3> points;
      std::vector<uint32_t> faces;
      const auto column=[&](float x,float y) {
        const auto n=uint32_t(points.size());
        points.emplace_back(x,y,-1);
        points.emplace_back(x,y,1);
        if(n>0)
          faces.insert(faces.end(),{n-2,n+1,n-1,n-2,n,n+1});
        };
      column(-2,0);
      if(rise<0)
        column(-1,0);
      column(0,0);
      if(!ramp) {
        column(0,rise);
        if(rise>0)
          column(1,rise);
        }
      column(2,end);
      PhysicVbo mesh(&points);
      mesh.addIndex(faces,0,faces.size(),asset::MaterialGroup::STONE);
      JPH::StaticCompoundShapeSettings settings;
      const auto addPart=[&](size_t first,size_t last) {
        JPH::VertexList vertices;
        JPH::IndexedTriangleList triangles;
        for(const auto& p:points)
          vertices.emplace_back(p.GetX(),p.GetY(),p.GetZ());
        for(size_t i=first;i<last;i+=3)
          triangles.emplace_back(faces[i],faces[i+2],faces[i+1],0,uint32_t(i/3));
        JPH::MeshShapeSettings child(std::move(vertices),std::move(triangles));
        child.mPerTriangleUserData=true;
        const auto shape=child.Create();
        require(!shape.HasError(),"failed to create terrain feature mesh");
        settings.AddShape(JPH::Vec3::sZero(),JPH::Quat::sIdentity(),shape.Get().GetPtr());
        };
      const auto split=rise>0 ? faces.size()-6 : 6;
      addPart(0,split);
      addPart(split,faces.size());
      const auto shape=settings.Create();
      require(!shape.HasError(),"failed to create terrain feature compound");
      CollisionWorld whole,world;
      auto reference=whole.addCollisionBody(mesh.shape(),at(0,0,0),0,DynamicWorld::C_Landscape,false,false,&mesh);
      auto terrain=world.addChunkedLandscape(shape.Get(),mesh,0);
      const auto checkFace=[&](Tempest::Vec3 from,Tempest::Vec3 to) {
        const auto hit=world.rayCast(from,to,landscapeMask);
        const auto ref=whole.rayCast(from,to,landscapeMask);
        require(hit.hasHit && ref.hasHit,"missing terrain feature");
        requireNear(hit.fraction,ref.fraction,1.e-5f,"terrain face moved at seam");
        requireNear(hit.normal.x,ref.normal.x,1.e-5f,"terrain face orientation changed at seam");
        return hit;
        };
      const auto floor=checkFace({100,100,20},{100,-200,20});
      requireNear(floor.point.y,ramp ? 15.f : rise*100.f,.01f,"wrong floor height behind seam");
      if(!ramp) {
        const float side=rise>0 ? -1.f : 1.f;
        const auto wall=checkFace({side*75,rise*50,20},{-side*75,rise*50,20});
        requireNear(wall.normal.x,side,.001f,"real vertical face must block from the exposed side");
        }
      const float start=rise<0 ? -131.f : -80.f;
      auto cv=world.createVirtualCharacter(25,180,{start,0,20});
      auto other=whole.createVirtualCharacter(25,180,{start,0,20});
      CollisionWorld::CharacterMoveResult actual;
      float cvDeviation=0;
      for(int frame=0;frame<(ramp ? 75 : rise>0 ? 100 : 90);++frame) {
        const Tempest::Vec3 delta(frame<30 ? 0.f : 3.4f,0,0);
        actual=cv->move(delta,17,50,.785398163f,80,nullptr);
        const auto expected=other->move(delta,17,50,.785398163f,80,nullptr);
        require(actual.grounded==expected.grounded,"terrain feature changed character support");
        cvDeviation=std::max({cvDeviation,std::abs(actual.position.x-expected.position.x),
                              std::abs(actual.position.y-expected.position.y)});
        }
      require(cvDeviation<=.5f,"character diverged at terrain feature");
      if(ramp)
        require(actual.grounded && actual.position.y>5,"character must ascend the slope");
      else if(rise>0)
        require(actual.grounded && actual.position.x>100 && actual.position.y>29,"character must reach the upper plateau");
      else
        require(!actual.grounded && actual.position.y<0,"character must leave the cliff");
      cv.reset();
      other.reset();
      auto box=world.addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),at(start,10,20),0,1);
      auto control=whole.addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),at(start,10,20),0,1);
      box->setVelocity({200,0,0},{});
      control->setVelocity({200,0,0},{});
      for(int frame=0;frame<(rise<0 ? 60 : 45);++frame) {
        world.tick(17);
        whole.tick(17);
        }
      const auto p=box->position(),ref=control->position();
      std::printf("Seam feature %s box x/y cm %.3f %.3f whole %.3f %.3f CV max delta %.3f cm\n",
                  ramp ? "ramp" : rise>0 ? "step" : "cliff",p.x,p.y,ref.x,ref.y,cvDeviation);
      requireNear(p.x,ref.x,.5f,"terrain feature changed box travel");
      requireNear(p.y,ref.y,.5f,"terrain feature changed box height");
      if(ramp)
        require(p.x>25 && p.y>13,"box must climb the ramp");
      else if(rise>0)
        require(p.x<0 && p.y<20,"step must block the box");
      else
        require(p.x>25 && p.y<0,"box must fall off the cliff");
      }
    }

  enum class SeamMode { Legacy, Static, Before, During, After, Return };

  static void awaitSurface(TerrainWindow& window,const TerrainDemand& target) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while(window.update(target)==TerrainWindow::State::Loading) {
      require(std::chrono::steady_clock::now()<deadline,"terrain publication timed out");
      std::this_thread::yield();
      }
    if(!window.error().empty())
      throw std::runtime_error(window.error());
    }

  static size_t runSeamMatrix(SeamMode mode,const char* name,const PhysicVbo& mesh,const PhysicVbo& controlMesh,
                              const JPH::ShapeRefC& base,const JPH::ShapeRefC& extended,
                              std::shared_ptr<const CollisionPages> pages={}) {
    CollisionWorld whole;
    auto moving=pages ? TerrainQueries::createMoving(pages,{128,1024*1024}) : nullptr;
    auto fixed=moving ? nullptr : std::make_unique<CollisionWorld>();
    auto& world=moving ? moving->collision() : *fixed;
    const auto stage=[&](bool add) {
      const ChunkId lo{-1,-1},hi{add ? 1 : 0,0};
      awaitSurface(moving->terrainWindow(),{lo,hi,lo,hi});
      };
    if(moving)
      stage(false);
    // The control differs only by having no cut. Without the same edge filter
    // the box sinks up to 6 mm on internal edges of the whole mesh.
    auto wholeBody=whole.addChunkedLandscape(controlMesh.shape(true),controlMesh,0);
    auto terrain=moving ? nullptr : mode==SeamMode::Legacy ?
        world.addCollisionBody(base,at(0,0,0),0,DynamicWorld::C_Landscape,false,false,&mesh) :
        world.addChunkedLandscape(base,mesh,0);
    require(world.bodyCount()==1,"terrain must have exactly one body");
    const auto probe=[&]() {return world.rayCast({125,50,-3050},{125,-50,-3050},landscapeMask);};
    const auto first=probe();
    require(first.hasHit && first.body,"missing seam support");
    const auto id=first.body->nativeId();
    const auto publish=[&](bool add) {
      const auto epoch=world.landscapeStaticEpoch();
      if(moving)
        stage(add);
      else
        terrain->setShape(add ? extended : base);
      const auto now=probe();
      require(now.body && now.body->nativeId()==id && world.landscapeStaticEpoch()!=epoch,"stale terrain or replaced body");
      if(moving) {
        require(now.sourceTriangle!=uint32_t(-1) && now.sourceTriangle==first.sourceTriangle,
                "reloading neighbouring pages changed the support ID");
        require(moving->terrainReady({9200,50,-3050},{9200,-50,-3050})==add,"wrong terrain query coverage");
        if(!add)
          return;
        }
      const auto hit=world.rayCast({9200,50,-3050},{9200,-50,-3050},landscapeMask);
      require(hit.hasHit==add && (!add || (hit.sector && std::string_view(hit.sector)=="east")),
              "neighbour publication failed to update coverage or metadata");
      };

    constexpr uint64_t dt=17;
    constexpr float seconds=float(dt)*.001f,halfRoute=600.f;
    size_t passedCount=0;
    for(const bool corner:{false,true})
      for(const float speed:{180.f,400.f})
        for(const float angle:{90.f,45.f,10.f}) {
          const float radians=angle*.01745329252f;
          using Tempest::Vec3;
          const Vec3 direction=angle==90.f ? Vec3(1,0,0) : Vec3(std::sin(radians),0,std::cos(radians));
          const Vec3 center(0,0,corner ? 0.f : -1600.f);
          const auto initial=center-direction*halfRoute;
          const auto progress=[&](const Vec3& p) {
            return (p.x-center.x)*direction.x+(p.z-center.z)*direction.z;
            };
          const auto displacement=direction*(speed*seconds);
          const int frames=int(std::ceil(2.f*halfRoute/(speed*seconds)));
          const int change=mode==SeamMode::Before ? frames/3 : mode==SeamMode::During ? frames/2 :
                           mode==SeamMode::After ? frames*2/3 : -1;
          const bool returning=mode==SeamMode::Return;
          auto cv=world.createVirtualCharacter(25,180,initial);
          auto reference=whole.createVirtualCharacter(25,180,initial);
          cv->setDiagnosticsEnabled(true);
          CollisionWorld::CharacterMoveResult state,expected;
          const auto move=[&](const Vec3& delta) {
            state=cv->move(delta,dt,50,.785398163f,80,nullptr);
            expected=reference->move(delta,dt,50,.785398163f,80,nullptr);
            };
          for(int frame=0;frame<30;++frame)
            move({});
          require(state.grounded && expected.grounded,"seam characters must settle before measuring");
          const auto settled=state.position;
          float height=0,verticalSpeed=0,speedLoss=0;
          size_t airborne=0,stairsAttempted=0,stairsSucceeded=0;
          const auto step=[&](float sign) {
            const auto previous=state.position,previousExpected=expected.position;
            move(displacement*sign);
            CharacterVirtualDiagnostics diagnostic;
            require(cv->diagnostics(diagnostic),"missing native ground and stair diagnostics");
            height=std::max(height,std::abs(state.position.y-expected.position.y));
            verticalSpeed=std::max({verticalSpeed,std::abs(state.position.y-previous.y)/seconds,
                                    std::abs(state.velocity.y)});
            require(expected.grounded,"whole-body seam control must stay grounded");
            if(sign!=0) {
              const auto actualDelta=state.position-previous,expectedDelta=expected.position-previousExpected;
              const float advance=sign*(actualDelta.x*direction.x+actualDelta.z*direction.z);
              const float wanted=sign*(expectedDelta.x*direction.x+expectedDelta.z*direction.z);
              require(wanted>0,"whole-body character must advance each frame");
              speedLoss=std::max(speedLoss,1.f-advance/wanted);
              }
            airborne+=!state.grounded || diagnostic.afterStairs.groundState!=0 ? 1 : 0;
            stairsAttempted+=diagnostic.stairAttempted ? 1 : 0;
            stairsSucceeded+=diagnostic.stairSucceeded ? 1 : 0;
            };
          for(int frame=0;frame<frames;++frame) {
            if(frame==change)
              publish(true);
            if(returning && frame==frames/2) {
              require(std::abs(progress(state.position))<25,"character must stop astride the seam");
              publish(true);
              for(int wait=0;wait<30;++wait)
                step(0);
              }
            step(1);
            }
          const float cvTravel=progress(state.position)-progress(settled);
          bool crossed=state.position.x>0 && progress(state.position)>25;
          if(returning) {
            for(int frame=0;frame<frames;++frame) {
              if(frame==frames/2)
                publish(false);
              step(-1);
              }
            crossed &= state.position.x<0 && progress(state.position)<-25;
            }
          if(change>=0)
            publish(false);
          cv.reset();
          reference.reset();

          auto box=world.addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),at(initial.x,10,initial.z),0,1);
          auto control=whole.addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),at(initial.x,10,initial.z),0,1);
          for(int frame=0;frame<120;++frame) {
            world.tick(dt);
            whole.tick(dt);
            }
          const auto boxStart=box->position();
          float boxBounce=0;
          size_t unsupported=0;
          const auto drive=[&](float sign) {
            box->setVelocity(direction*(speed*sign),{});
            control->setVelocity(direction*(speed*sign),{});
            };
          const auto tick=[&]() {
            world.tick(dt);
            whole.tick(dt);
            require(std::abs(control->position().y-10)<=.5f,"whole-body box control must stay at rest height");
            // Preserve the original upward-only baseline. The candidate must
            // also stay within tolerance below its settled height.
            const auto drift=box->position().y-boxStart.y;
            boxBounce=std::max({boxBounce,mode==SeamMode::Legacy ? drift : std::abs(drift),
                                std::abs(box->position().y-control->position().y)});
            if(world.overlaps(*box,.5f,landscapeMask).empty())
              ++unsupported;
            };

          drive(1);
          for(int frame=0;frame<frames;++frame) {
            if(frame==change)
              publish(true);
            if(returning && frame==frames/2) {
              require(std::abs(progress(box->position()))<10,"neighbour must change with box on seam");
              publish(true);
              }
            tick();
            }
          const float boxTravel=progress(box->position())-progress(boxStart);
          crossed &= box->position().x>0 && progress(box->position())>10;
          if(returning) {
            // Allow the Jolt sleep test to reset before reversing the trajectory.
            drive(0);
            for(int wait=0;wait<120;++wait)
              tick();
            require(box->isSleeping() && control->isSleeping(),"both boxes must rest before reversing");
            drive(-1);
            for(int frame=0;frame<frames;++frame) {
              if(frame==frames/2) {
                require(std::abs(progress(box->position()))<10,"box must stop astride the seam");
                drive(0);
                for(int wait=0;wait<120;++wait)
                  tick();
                require(box->isSleeping() && control->isSleeping(),"both boxes must settle on seam");
                publish(false);
                tick();
                require(box->isSleeping(),"removing a distant neighbour woke the box");
                drive(-1);
                }
              tick();
              }
            crossed &= box->position().x<0 && progress(box->position())<-10;
            }
          if(change>=0)
            publish(false);
          const bool inTolerance=height<=.5f && verticalSpeed<=10.f && airborne==0 && stairsSucceeded==0 &&
                            speedLoss<=.05f && cvTravel>halfRoute+25.f && boxBounce<=.5f &&
                            boxTravel>halfRoute+10.f;
          const bool passed=inTolerance && (mode==SeamMode::Legacy || (crossed && unsupported==0 && stairsAttempted==0));
          passedCount+=passed ? 1 : 0;
          const char* outcome=passed ? "PASS" : mode==SeamMode::Legacy ? "BASELINE_MISS" : "FAIL";
          std::printf("Seam %s %s %.0f %.0f %.6f %.6f %zu %zu %zu %.6f %.6f %zu %.6f %.6f %s\n",
                      name,corner ? "corner" : "edge",double(speed),double(angle),double(height*10.f),
                      double(verticalSpeed*.01f),airborne,stairsAttempted,stairsSucceeded,double(speedLoss*100.f),
                      double(boxBounce*10.f),unsupported,double(cvTravel),double(boxTravel),outcome);
          }
    std::printf("Seam matrix %s: %zu/12 passed\n",name,passedCount);
    return passedCount;
    }

  static void checkSeamRays(const PhysicVbo& mesh,const PhysicVbo& controlMesh,
                            const JPH::ShapeRefC& base,const JPH::ShapeRefC& extended) {
    CollisionWorld whole,world;
    auto reference=whole.addCollisionBody(controlMesh.shape(true),at(0,0,0),0,DynamicWorld::C_Landscape,false,false,&controlMesh);
    auto terrain=world.addChunkedLandscape(base,mesh,0);
    size_t mismatches=0;
    const auto probe=[&](float x,float z) {
      const auto hit=world.rayCast({x,100,z},{x,-100,z},landscapeMask);
      const auto ref=whole.rayCast({x,100,z},{x,-100,z},landscapeMask);
      require(hit.hasHit && ref.hasHit && hit.sector && ref.sector,"missing seam ray or sector");
      if(hit.material!=ref.material || std::string_view(hit.sector)!=ref.sector) {
        std::printf("Seam metadata at %.1f,%.1f cm: %s vs %s\n",double(x),double(z),hit.sector,ref.sector);
        ++mismatches;
        }
      };
    for(const auto& shape:{base,extended,base}) {
      terrain->setShape(shape);
      for(float offset:{-.1f,0.f,.1f}) {
        probe(offset,-1650);
        probe(-1650,offset);
        for(float z:{-.1f,0.f,.1f})
          probe(offset,z);
        }
      }
    require(mismatches==0,"seam ray material or sector differs from the whole terrain");
    }

  static TerrainDemand strip(int lo,int hi) {
    return {{lo,0},{hi,0},{lo,0},{hi,0}};
    }

  static void checkStreamedObjects(DynamicWorld& scene) {
    auto& window=scene.terrainWindow();
    auto& world=scene.collision();
    const auto box=[](Tempest::Vec3 size) {
      return std::unique_ptr<PhysicMeshShape>(PhysicMeshShape::load(PackedMesh(movableCollisionBox(size),PackedMesh::PK_Visual)));
      };
    const auto house=box({3600,240,240}),gate=box({20,300,460}),deck=box({400,20,400});
    const auto closed=at(28000,150,4500),open=at(28000,150,5300);
    auto building=scene.addStaticObj(house.get(),at(20000,120,900),"house");
    auto door=scene.addMovableObj(gate.get(),closed,"door");
    require(!building.isEmpty() && building.nativeId()==UINT32_MAX && door.nativeId()==UINT32_MAX,
            "object registration eagerly created distant bodies");
    // Neither cell has any WCP faces. Only the east cell contains the origin.
    awaitSurface(window,strip(2,2));
    const auto id=building.nativeId();
    bool rejected=false;
    try { world.rayCast({27700,90,4500},{28300,90,4500},objectMask); }
    catch(const std::runtime_error&) { rejected=true; }
    require(rejected,"an unloaded door cannot be reported as a clear passage");
    require(world.bodyCount()==1 && id!=UINT32_MAX && scene.rayStatic({18800,300,875},{18800,0,875}).hasCol,
            "a building must be present in its western cell without land");
    awaitSurface(window,strip(2,3));
    const auto counts=world.staticTriangles([](const auto&){},true);
    require(counts[1]==1 && counts[3]==1 && building.nativeId()==id && world.bodyCount()==1,
            "navigation export must include each placement once, even a detached mover");
    awaitSurface(window,strip(3,3));
    require(building.nativeId()==id && world.bodyCount()==1,"crossing duplicated or replaced a building");
    {
      auto wall=scene.addStaticObj(gate.get(),at(29000,150,4500),"wall");
      bool staged=false;
      constexpr int n=TerrainObjects::Subdivisions;
      const ChunkId west{3*n,0},east{4*n,0},westEnd{4*n-1,n-1},eastEnd{5*n-1,n-1};
      try {
        world.terrainQueries()->objects()->publish(east,eastEnd,[&] {
          staged=door.nativeId()!=UINT32_MAX && wall.nativeId()!=UINT32_MAX && world.bodyCount()==3;
          throw std::runtime_error("injected surface failure");
          });
        }
      catch(const std::runtime_error&) {}
      require(staged && building.nativeId()==id && door.nativeId()==UINT32_MAX &&
              wall.nativeId()==UINT32_MAX && world.bodyCount()==1,"failed placement batch changed the active window");
      auto& objects=*world.terrainQueries()->objects();
      objects.publish(west,eastEnd,[] {});
      const auto lastSlot=JPH::BodyID(wall.nativeId()).GetIndex();
      objects.publish(west,westEnd,[] {});
      require(door.nativeId()==UINT32_MAX && wall.nativeId()==UINT32_MAX &&
              building.nativeId()==id && world.bodyCount()==1,"mixed removal batch left stale bodies");
      objects.publish(west,eastEnd,[] {});
      require(JPH::BodyID(door.nativeId()).GetIndex()==lastSlot,"batch removal changed Jolt slot reuse order");
      objects.publish(west,westEnd,[] {});
    }

    scene.setClothEnabled(true);
    const auto prepareDoor=[&] {
      const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
      window.prepare(strip(4,4));
      while(!window.stats().prepared) {
        require(window.error().empty() && std::chrono::steady_clock::now()<deadline,"portal read failed");
        std::this_thread::yield();
        }
      require(building.nativeId()==id && door.nativeId()==UINT32_MAX,"preparation replaced the departure zone");
      };
    prepareDoor();
    window.cancelPreparation();
    require(!window.stats().prepared && building.nativeId()==id,"cancelled portal published a surface");
    prepareDoor();
    int token=0;
    door.setPayloadPtr(&token);
    door.setObjMatrix(open);
    awaitSurface(window,strip(4,4));
    require(building.nativeId()==UINT32_MAX && door.nativeId()!=UINT32_MAX,"wrong placements after crossing");
    const auto reads=window.stats().reads;
    auto westHalf=strip(4,4);
    westHalf.objectsHi.x=TerrainObjects::cell(27000);
    const Tempest::Vec3 hinge{28000,150,5300};
    require(window.canAdvance(westHalf) && door.nativeId()==UINT32_MAX && !scene.terrainReady(hinge,hinge),
            "a loaded terrain page advertised a door outside the placement window");
    require(window.canAdvance(strip(4,4)) && door.nativeId()!=UINT32_MAX && scene.terrainReady(hinge,hinge) &&
            window.stats().reads==reads,"re-entering a placement strip reloaded terrain or lost the door");
    const auto passage=[&](bool clear) {
      const auto hit=scene.rayStatic({27700,90,4500},{28300,90,4500});
      require(hit.hasCol!=clear && (clear || hit.uptr==&token),"door ray lost live state or identity");
      zenkit::ModelHierarchy hierarchy{};
      hierarchy.collision_bbox={{-25,0,-25},{25,180,25}};
      Skeleton shape(asset::fromZenKit(hierarchy),nullptr,"STREAMED_NPC");
      auto walker=scene.addGhostObj(&shape);
      walker.setPosition({27700,10,4500});
      require(!walker.hasCollision(),"NPC passage starts in contact");
      DynamicWorld::CollisionTest result;
      require(walker.testMove({28300,10,4500},result)==clear,
              clear ? "open door blocked NPC passage" : "closed door allowed NPC passage");
      };
    passage(true);
    door.setObjMatrix(closed);
    passage(false);
    door.setObjMatrix(open);
    passage(true);
    const auto checkCloth=[&](float y) {
      const auto hit=scene.floorRay({28500,400,3100},500);
      require(hit.hasCol,"missing floor under cloth");
      requireNear(hit.v.y,y,.05f,"wrong cloth fallback state");
      };
    checkCloth(0);
    scene.setClothEnabled(false);
    checkCloth(200);
    awaitSurface(window,strip(2,2));
    require(door.nativeId()==UINT32_MAX && world.bodyCount()==1,"cloth or door remained in an empty cell");
    door.setObjMatrix(closed);
    awaitSurface(window,strip(4,4));
    passage(false);
    checkCloth(200);
    scene.setClothEnabled(true);
    checkCloth(0);

    awaitSurface(window,strip(2,2));
    auto platform=scene.addMovableObj(deck.get(),at(18900,90,3500),"platform");
    const auto support=platform.nativeId();
    auto rider=world.createVirtualCharacter(25,180,{18900,100,3500});
    auto state=rider->move({},17,50,.785398163f,80,nullptr);
    require(state.grounded,"rider did not find the platform");
    const auto initial=state.position;
    float drift=0;
    for(int frame=1;frame<=150;++frame) {
      const float dx=4.f*float(frame);
      if(frame==45) awaitSurface(window,strip(2,3));
      if(frame==105) awaitSurface(window,strip(3,3));
      platform.setObjMatrix(at(18900+dx,90,3500));
      world.tick(17);
      state=rider->move({},17,50,.785398163f,80,nullptr);
      require(platform.nativeId()==support && state.grounded,"moving window dropped a rider");
      drift=std::max(drift,(state.position-initial-Tempest::Vec3(dx,0,0)).length());
      }
    require(drift<1.f,"streamed platform lost passenger position");
    rider.reset();
    platform.setObjMatrix(at(16100,90,3500));
    require(platform.nativeId()==UINT32_MAX,"off-window platform retained a stale body");
    platform.setObjMatrix(at(16200,90,3500));
    awaitSurface(window,strip(2,2));
    require(platform.nativeId()!=UINT32_MAX && scene.rayStatic({16250,150,3500},{16250,0,3500}).hasCol,
            "returning platform lost its movement phase");
    awaitSurface(window,strip(3,3));
    require(platform.nativeId()==UINT32_MAX,"stale platform index in previous cell");
    std::printf("Streamed objects: building, door ray and NPC, cloth, 150 supported steps, drift %.4f cm\n",double(drift));
    }

  static void testStreamedEnvironment(const CookedSet& set) {
    asset::WorldMesh mesh;
    mesh.materials.resize(2);
    mesh.materials[0].group=asset::MaterialGroup::STONE;
    mesh.materials[1].group=asset::MaterialGroup::WATER;
    const auto plane=[&](float a,float b,float y,uint32_t material,bool twoSided=false) {
      const auto i=uint32_t(mesh.vertices.size());
      mesh.vertices.insert(mesh.vertices.end(),{{a,y,200},{a,y,5900},{b,y,5900},{b,y,200}});
      auto& p=mesh.polygons;
      p.vertex_indices.insert(p.vertex_indices.end(),{i,i+2,i+1,i,i+3,i+2});
      if(twoSided)
        p.vertex_indices.insert(p.vertex_indices.end(),{i,i+1,i+2,i,i+2,i+3});
      p.material_indices.insert(p.material_indices.end(),twoSided ? 4 : 2,material);
      };
    plane(200,5900,-400,0);
    plane(200,5000,0,1,true);
    plane(1500,2700,-80,0,true);
    plane(3500,5900,-35,0);
    plane(6800,11200,130,1,true);
    plane(26000,30500,0,0);
    auto cloth=movableFloor();
    for(auto& v:cloth.vertices) {
      v.x+=28500;
      v.y+=200;
      v.z+=2150; // keep the cloth clear of the doorway, also when rigid
      }
    CollisionPages::cook(set,mesh,{});
    auto pages=std::make_shared<CollisionPages>(CollisionPages::open(set));
    auto scene=TerrainQueries::createMoving(pages,{128,1024*1024},{},&cloth);
    DynamicWorld resident(nullptr,mesh,&cloth);
    auto& window=scene->terrainWindow();
    checkStreamedObjects(*scene);
    awaitSurface(window,strip(0,0));
    const auto probe=[&](float x,float y,bool wet) {
      const Tempest::Vec3 p{x,y,1250},above{x,250,1250},below{x,-500,1250};
      const auto local=scene->waterRay(p,0),full=resident.waterRay(p,0);
      require(local.hasCol==wet && local.hasCol==full.hasCol,"water through a roof or beyond the shore");
      if(wet)
        requireNear(local.wdepth,full.wdepth,.01f,"streamed water height differs");
      const auto floor=scene->floorRay(above,800),control=resident.floorRay(above,800);
      require(floor.hasCol==control.hasCol,"streamed water changed solid support");
      if(control.hasCol)
        requireNear(floor.v.y,control.v.y,.01f,"streamed floor differs at the shore");
      require(scene->cameraRay(above,below).waterCol==resident.cameraRay(above,below).waterCol,
              "camera water count differs");
      };
    probe(800,-150,true);
    probe(2150,-120,false);
    probe(2150,-50,true);
    probe(4100,-20,true);
    probe(5400,-20,false);
    {
      const auto floating=[](DynamicWorld& world) {
        auto body=world.collision().addDynamicBody(new JPH::BoxShape({.2f,.2f,.2f}),at(800,-8,1400),.7f,44.8f,
                                                   DynamicWorld::C_Item,true);
        body->setBuoyancyFraction(.7f);
        return body;
        };
      auto box=floating(*scene),control=floating(resident);
      std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> falling;
      for(int frame=0;frame<180;++frame) {
        if(frame==30) {
          // Exercise multiple collision batches at publication while keeping
          // the same floating body and contacts across both window changes.
          for(int i=0;i<17;++i)
            falling.push_back(scene->collision().addDynamicBody(new JPH::BoxShape({.1f,.1f,.1f}),
                                                                 at(3000.f+50.f*i,2000,1400),0,1));
          awaitSurface(window,strip(0,1));
          require(scene->collision().activeRigidBodyCount()>16,"missing active bodies at window expansion");
          }
        if(frame==90) {
          falling.clear();
          awaitSurface(window,strip(0,0));
          }
        scene->collision().tick(17);
        resident.collision().tick(17);
        requireNear(box->position().y,control->position().y,.1f,"buoyancy changed at publication");
        }
      require(std::abs(box->position().y)<20,"floating box sank");
      }
    ElementalField field;
    ElementalCfg::setBenchSwitch(1);
    field.addFrost({850,0,2550},65,1);
    scene->tickElemental(field,.017f,{},false);
    require(scene->isOnFrozenWater({850,2,2550}),"missing ice above active water");
    awaitSurface(window,strip(1,1));
    require(!scene->elementalStats().iceSlabs && !window.stats().triangles && scene->collision().bodyCount()==1,
            "water-only cell kept solid terrain or ice");
    probe(7500,30,true);
    awaitSurface(window,strip(0,0));
    require(scene->isOnFrozenWater({850,2,2550}),"republication forgot frozen water");
    field.clear();
    scene->tickElemental(field,.017f,{},false);
    ElementalCfg::setBenchSwitch(-1);
    require(!scene->elementalStats().iceSlabs,"thawed ice kept blocking the shore");
    awaitSurface(window,strip(2,2));
    require(scene->collision().bodyCount()==0 && !window.stats().waterTriangles,"empty cell retained water or placements");
    std::puts("Streamed water: shore, cave, water-only, camera, 180 buoyancy steps, ice and thaw passed");

    Bounds cube;
    cube.assign(std::pair(Tempest::Vec3(-20,-20,-20),Tempest::Vec3(20,20,20)));
    auto west=scene->addDynamicObj(at(16000,100,3500),cube,asset::MaterialGroup::WOOD);
    auto gap=scene->addDynamicObj(at(22000,100,3500),cube,asset::MaterialGroup::WOOD);
    auto east=scene->addDynamicObj(at(28000,100,3500),cube,asset::MaterialGroup::WOOD);
    const auto id=west.nativeId();
    const std::array split{strip(2,2),strip(4,4)};
    require(id!=UINT32_MAX && east.nativeId()==UINT32_MAX,"unexpected initial dynamic residency");
    require(window.tryPrime(split) && west.nativeId()==id && east.nativeId()!=UINT32_MAX && gap.nativeId()==UINT32_MAX,
            "separate players must not activate dynamic bodies in the gap");
    awaitSurface(window,strip(2,2));
    require(west.nativeId()==id && east.nativeId()==UINT32_MAX && scene->collision().bodyCount()==1,
            "a departing player retained a dynamic body or replaced another player's body");
    window.reset();
    require(west.nativeId()==UINT32_MAX && scene->collision().bodyCount()==0,"last player left dynamic bodies resident");
    require(window.tryPrime(split) && west.nativeId()!=UINT32_MAX && east.nativeId()!=UINT32_MAX && gap.nativeId()==UINT32_MAX,
            "players did not recover their dynamic bodies on return");
    }

  void testCompoundChunkSeams() {
    // The first four cells reproduce #616. The eastern neighbour changes the
    // compound bounds and subshape IDs during a live crossing.
    constexpr uint32_t cells=16, side=2*cells+1;
    std::vector<JPH::Vec3> vertices;
    for(int x=-int(cells);x<=2*int(cells);++x)
      for(int z=-int(cells);z<=int(cells);++z)
        vertices.emplace_back(float(x)*4.f,0,float(z)*4.f);
    PhysicVbo mesh(&vertices),controlMesh(&vertices);
    std::array<std::vector<uint32_t>,5> indices;
    const char* sectors[]={"south-west","north-west","south-east","north-east","east"};
    std::array<JPH::ShapeRefC,5> children;
    const auto originOf=[](uint32_t part) {
      return JPH::Vec3(float(int(part/2)-1)*64.f,0,float(int(part%2)-1)*64.f);
      };
    for(uint32_t part=0;part<children.size();++part) {
      const auto x=part/2, z=part%2;
      auto& source=indices[part];
      for(uint32_t localX=0;localX<cells;++localX)
        for(uint32_t localZ=0;localZ<cells;++localZ) {
          const uint32_t a=(x*cells+localX)*side+z*cells+localZ,b=a+1,c=a+side+1,d=a+side;
          source.insert(source.end(),{a,c,b,a,d,c});
          }
      const auto material=(x+z)%2==0 ? asset::MaterialGroup::STONE : asset::MaterialGroup::WOOD;
      mesh.addIndex(source,0,source.size(),material,sectors[part]);
      if(part<4)
        controlMesh.addIndex(source,0,source.size(),material,sectors[part]);
      const auto origin=originOf(part);
      JPH::VertexList childVertices;
      JPH::IndexedTriangleList triangles;
      for(uint32_t localX=0;localX<=cells;++localX)
        for(uint32_t localZ=0;localZ<=cells;++localZ)
          childVertices.emplace_back(float(localX)*4.f,0,float(localZ)*4.f);
      const auto localIndex=[&](uint32_t index) {
        return (index/side-x*cells)*(cells+1)+(index%side-z*cells);
        };
      // Match PhysicVbo::shape(true): split each 4 m square's long diagonal,
      // keep its original triangle userdata, and translate to a local origin.
      for(size_t i=0;i<source.size();i+=6) {
        const auto midpoint=(vertices[source[i]]+vertices[source[i+1]])*.5f-origin;
        const auto mid=uint32_t(childVertices.size());
        childVertices.emplace_back(midpoint.GetX(),midpoint.GetY(),midpoint.GetZ());
        const auto a=localIndex(source[i]),c=localIndex(source[i+1]),b=localIndex(source[i+2]),d=localIndex(source[i+4]);
        const auto triangle=part*2*cells*cells+uint32_t(i/3);
        triangles.emplace_back(c,mid,b,0,triangle);
        triangles.emplace_back(mid,a,b,0,triangle);
        triangles.emplace_back(a,mid,d,0,triangle+1);
        triangles.emplace_back(mid,c,d,0,triangle+1);
        }
      JPH::MeshShapeSettings child(std::move(childVertices),std::move(triangles));
      child.mPerTriangleUserData=true;
      const auto shape=child.Create();
      require(!shape.HasError(),"compound seam fixture must create each 64 m MeshShape");
      children[part]=shape.Get();
      }
    const auto build=[&](bool extended) {
      JPH::StaticCompoundShapeSettings settings;
      if(extended)
        settings.AddShape(originOf(4),JPH::Quat::sIdentity(),children[4].GetPtr());
      for(uint32_t i=0;i<4;++i)
        settings.AddShape(originOf(i),JPH::Quat::sIdentity(),children[i].GetPtr());
      const auto shape=settings.Create();
      require(!shape.HasError(),"compound seam fixture must build the terrain");
      return JPH::ShapeRefC(shape.Get());
      };
    const auto base=build(false),extended=build(true);
    const auto run=[&](SeamMode mode,const char* name) {
      return runSeamMatrix(mode,name,mesh,controlMesh,base,extended);
      };
    std::puts("Seam mode kind speed_cm_s angle_deg height_mm vertical_m_s airborne stairs_attempted "
              "stairs_succeeded speed_loss_pct box_bounce_mm unsupported cv_travel_cm box_travel_cm result");
    testChunkTerrainFeatures();
    run(SeamMode::Legacy,"legacy");
    const auto stationary=run(SeamMode::Static,"static");
    const auto before=run(SeamMode::Before,"before");
    const auto during=run(SeamMode::During,"during");
    const auto after=run(SeamMode::After,"after");
    const auto back=run(SeamMode::Return,"return");
    checkSeamRays(mesh,controlMesh,base,extended);
    require(stationary==12 && before==12 && during==12 && after==12 && back==12,
            "chunked landscape must pass every seam matrix");
    std::puts("Chunked landscape passed 60/60 crossings, 45 metadata rays and 3 terrain features");

    // Same geometry, tolerances and solver steps, now using real file reads,
    // eviction and tick-boundary publication. Only the test controls the frame
    // of completion, so each transition hits the specified point on the seam.
    asset::WorldMesh source;
    for(const auto& v:vertices)
      source.vertices.push_back({100*v.GetX(),100*v.GetY(),100*v.GetZ()});
    for(uint32_t i=0;i<indices.size();++i) {
      auto& mat=source.materials.emplace_back();
      mat.name=sectors[i];
      mat.group=(i/2+i%2)%2==0 ? asset::MaterialGroup::STONE : asset::MaterialGroup::WOOD;
      auto& p=source.polygons;
      p.vertex_indices.insert(p.vertex_indices.end(),indices[i].begin(),indices[i].end());
      p.material_indices.insert(p.material_indices.end(),indices[i].size()/3,i);
      }
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("gothic-seam-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(dir),"cannot create seam fixture");
    CookedSet set{};
    set.index=dir/"chunks.wci";
    testStreamedEnvironment(set);
    CollisionPages::cook(set,source,{});
    auto pages=std::make_shared<CollisionPages>(CollisionPages::open(set));
    const auto stream=[&](SeamMode mode,const char* name) {
      require(runSeamMatrix(mode,name,mesh,controlMesh,base,extended,pages)==12,"streamed landscape failed seam matrix");
      };
    stream(SeamMode::Static,"stream-static");
    stream(SeamMode::Before,"stream-before");
    stream(SeamMode::During,"stream-during");
    stream(SeamMode::After,"stream-after");
    stream(SeamMode::Return,"stream-return");
    fs::remove(dir/CollisionPages::FileName);
    fs::remove(dir);
    std::puts("Moving landscape passed 60/60 WCP crossings");
    }
  }
