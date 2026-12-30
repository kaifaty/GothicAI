#pragma once

#include <Tempest/Painter>
#include <Tempest/Matrix4x4>

#include "asset/worldtypes.h"

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <type_traits>
#include <vector>

#include "waypath.h"
#include "waypoint.h"
#include "wayheights.h"

class World;
class DbgPainter;
class WayHeights;
struct CookedSet;

class WayMatrix final {
  public:
    // scripting doc says 20m, but number seems to be incorrect
    // Vatras requires at least 8.1 meters; Vatras is broken in vanilla
    // Keroloth requires less than 8.18 meters
    // Abuyin requires less than 10 meters
    // Harry(CoM) requires less(!) than 8 meters (~7.96)
    // Gothic 1 range is identical
    // Vanilla is buggy here as Vatras can't reach his praying spot from teaching location
    static constexpr float distanceThreshold = 800.f;
    size_t probeCpuBytes() const;

    WayMatrix(World& owner, const asset::WayNet& dat);

    const WayPoint* findWayPoint (const Tempest::Vec3& at, const std::function<bool(const WayPoint&)>& filter) const;
    // Writes up to `maxCount` non-freepoint WayPoints strictly within `maxRadius` (`qDist < maxRadius^2`),
    // sorted by ascending `qDist` (breaking exact ties by descending `wpIdx`, matching `forEachPoint` + `lower_bound`).
    size_t          findNearestWayPoints(const Tempest::Vec3& at, float maxRadius,
                                         NearestWayPoint* out, size_t maxCount) const;
    const WayPoint* findFreePoint(const Tempest::Vec3& at, std::string_view name, const std::function<bool(const WayPoint&)>& filter) const;
    const WayPoint* findNextPoint(const Tempest::Vec3& at) const;

    void            addFreePoint (const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name);
    void            addStartPoint(const Tempest::Vec3& pos, const Tempest::Vec3& dir, std::string_view name);

    const WayPoint& startPoint() const;
    const WayPoint& deadPoint() const;
    void            buildIndex(const CookedSet* neighbour=nullptr,Tempest::Vec3 shift={},
                               const CookedSet* addon=nullptr,Tempest::Vec3 addonShift={});
    void            prepareFreePointVisibility();

    const WayPoint* findWayPoint(std::string_view name) const;
    const WayPoint* findPoint(std::string_view name, bool inexact) const;
    // 1-based ordinal of a freepoint among freePoints sharing its name (0 if not found in freePoints)
    int             freePointOrdinal(const WayPoint& point) const;
    // Freepoint at 1-based ordinal among freePoints sharing name (nullptr if out of range)
    const WayPoint* findFreePointByOrdinal(std::string_view name, int ordinal) const;
    void            marchPoints(DbgPainter& p) const;
    // every waypoint and freepoint of the world
    void            forEachPoint(const std::function<void(const WayPoint&)>& f) const;

    WayPath         wayTo(const WayPoint** begin, size_t beginSz, const Tempest::Vec3 exactBegin, const WayPoint& end) const;
    const WayHeights::Profile& groundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                             float stepHeight,float slopeCos);
    const WayHeights::Profile* tryGroundProfile(const Tempest::Vec3& from,const Tempest::Vec3& to,
                                                float stepHeight,float slopeCos,std::string* error=nullptr,bool cachedOnly=false);

  private:
    friend struct WorldDataContract;
    friend struct WayHeightsContract;
    friend struct WayMatrixContract;
    friend struct AiBridgePerfContract;
    struct BuildStats {
      size_t points = 0, hits = 0, misses = 0;
      double keyMs = 0, adjustMs = 0, indexMs = 0, laddersMs = 0, totalMs = 0, writeMs = 0;
      } stats;
    struct WayEdge {
      size_t a = 0;
      size_t b = 0;
      };
    struct WpKdNode final {
      float    x = 0.f;
      float    y = 0.f;
      float    z = 0.f;
      uint32_t wpIdx = 0;
      };
    struct FpKdNode final {
      float    x = 0.f;
      float    y = 0.f;
      float    z = 0.f;
      uint32_t fpIdx = 0;
      };
    static_assert(sizeof(FpKdNode) == 16);
    static_assert(std::is_trivially_copyable_v<FpKdNode>);
    struct NextPointEntry final {
      float    x = 0.f;
      float    y = 0.f;
      float    z = 0.f;
      uint32_t idx = 0;
      };
    struct PathHeapNode final {
      double   f   = 0.0;
      int64_t  g   = 0;
      uint32_t idx = 0;
      };
    struct WayBeginEntry final {
      uint32_t wpIdx    = 0;
      int64_t  offset   = 0;
      size_t   orderIdx = 0;
      bool     settled  = false;
      };
    struct QueryProbes final {
      size_t wayToExpanded         = 0;
      size_t wayToRelaxed          = 0;
      size_t fpNodesVisited        = 0;
      size_t fpCandidates          = 0;
      size_t ladderTreeVisits      = 0;
      size_t ladderEdgeChecks      = 0;
      size_t wpNearestNodesVisited = 0;
      size_t wpNearestCandidates   = 0;
      };
    static constexpr uint32_t InvalidIdx = std::numeric_limits<uint32_t>::max();

    World&                 world;
    std::unique_ptr<WayHeights> heightCache;

    std::vector<WayEdge>   edges;

    std::vector<WayPoint>  wayPoints;
    std::vector<WayPoint>  freePoints, startPoints;
    std::vector<WayPoint*> indexPoints;

    std::vector<WayPoint*>       fpInd;
    std::vector<const WayPoint*> freePointsByName;

    std::vector<WpKdNode>       wpKdTree;
    std::vector<NextPointEntry> nextPointByX;
    std::vector<uint32_t>       wpComponent;
    double                      wayHeuristicScale = 0.0;

    struct FpIndex {
      std::string                  key;
      std::vector<FpKdNode>        kdTree;
      std::vector<const WayPoint*> index;
      };
    mutable std::vector<FpIndex>          fpIndex;

    mutable uint32_t                      pathGen32 = 0;
    mutable std::vector<int64_t>          pathDist;
    mutable std::vector<uint32_t>         pathNodeGen;
    mutable std::vector<uint32_t>         pathParent;
    mutable std::vector<PathHeapNode>     pathHeap;
    mutable std::vector<WayBeginEntry>    beginScratch;
    mutable std::vector<const WayPoint*>  pathScratch;
    mutable size_t*                       lookupStepsProbe = nullptr;
    mutable QueryProbes*                  queryProbes      = nullptr;

    template<class KdNode>
    static void            buildKdTree(KdNode* nodes, size_t cnt, uint8_t depth);
    void                   adjustWaypoints(std::vector<WayPoint>& wp, WayHeights& heights);
    void                   rebuildFreePointIndex();
    void                   calculateLadderPoints();

    template<bool CountSteps>
    int                    freePointOrdinalImpl(const WayPoint& point, size_t* steps) const;
    template<bool CountSteps>
    const WayPoint*        findFreePointByOrdinalImpl(std::string_view name, int ordinal, size_t* steps) const;

    const FpIndex&         findFpIndex(std::string_view name) const;
    const WayPoint*        findFreePoint(const Tempest::Vec3& at, const FpIndex &ind,
                                         const std::function<bool(const WayPoint&)>& filter) const;
  };
