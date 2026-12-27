#include "collisionworld_internal.h"
#include "terrainqueries.h"

bool CollisionWorld::capsuleBlockEmpty(const JPH::Shape& shape, const Tempest::Vec3& firstCenter,
                                       const Tempest::Vec3& lastCenter) const {
  const auto boundsAt = [&](const Tempest::Vec3& p) {
    return shape.GetWorldSpaceBounds(JPH::RMat44::sTranslation(toMeters(p)),JPH::Vec3::sOne());
    };
  auto bounds = boundsAt(firstCenter);
  bounds.Encapsulate(boundsAt(lastCenter));
  // All original centers interpolate monotonically per axis. Enclose their native
  // query boxes, including separated contacts and a centimetre for transform rounding.
  bounds.ExpandBy(JPH::Vec3::sReplicate(npcContactDistance(shape.GetInnerRadius(),angularMotionDisc(shape))+0.01f));
  PhysicsDemand::Query query(demand,"capsule-block",toCentimeters(bounds.mMin),toCentimeters(bounds.mMax),
                             0,PhysicsDemand::Site::current(),true);
  struct Candidates final : JPH::TransformedShapeCollector {
    explicit Candidates(const JPH::AABox& bounds):bounds(bounds) {}
    void AddHit(const JPH::TransformedShape& leaf) override {
      // A single landscape body can cover the map. Ask its mesh tree for overlapping
      // leaves; even one candidate triangle keeps the original point queries.
      if(leaf.mShape->GetSubType()==JPH::EShapeSubType::Mesh) {
        JPH::Shape::GetTrianglesContext ctx;
        constexpr int n=JPH::Shape::cGetTrianglesMinTrianglesRequested;
        JPH::Float3 triangles[3*n];
        leaf.GetTrianglesStart(ctx,bounds,leaf.mShapePositionCOM);
        if(leaf.GetTrianglesNext(ctx,n,triangles)==0)
          return;
        }
      ForceEarlyOut();
      }
    const JPH::AABox& bounds;
    } candidates(bounds);
  if(terrain) {
    terrain->requireReady(toCentimeters(bounds.mMin),toCentimeters(bounds.mMax));
    if(terrain->land().body)
      terrain->land().shape.CollectTransformedShapes(bounds,candidates);
    if(terrain->starting())
      terrain->objects()->visitStartup(bounds,[&](const TerrainQueries::Surface& s) {
        if(!candidates.ShouldEarlyOut()) s.shape.CollectTransformedShapes(bounds,candidates);
        });
    if(candidates.ShouldEarlyOut())
      return false;
    }
  const auto& narrow = impl->readOnlyQueries ? impl->system.GetNarrowPhaseQueryNoLock() : impl->system.GetNarrowPhaseQuery();
  narrow.CollectTransformedShapes(bounds,candidates,QueryBroadPhaseFilter(npcContactLayers),
                                  QueryLayerFilter(npcContactLayers));
  return !candidates.ShouldEarlyOut();
  }
