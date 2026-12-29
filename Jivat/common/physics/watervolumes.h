#pragma once

#include <Tempest/Point>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Universal volumetric water bodies with dynamic level, viscosity, and flow sources/sinks.
// Strictly platform-layer: depends only on Tempest::Vec3 and the C++ standard library.
class WaterVolumes final {
  public:
    static constexpr size_t kInvalidBodyIndex    = size_t(-1);
    static constexpr float  kMaxCoordCm          = 1.0e6f;
    static constexpr float  kMaxFlowComponentCmS = 1.0e5f;
    static constexpr float  kMaxPortRateCmS      = 1.0e5f;
    static constexpr float  kMaxViscosity        = 1.0e4f;

    enum class Shape : uint8_t {
      Box,
      Cylinder,
      Sphere,
      };

    struct Body final {
      std::string   id;
      Shape         shape        = Shape::Box;
      Tempest::Vec3 center       = {};
      Tempest::Vec3 halfExtents  = {};
      float         radius       = 0.f;
      float         halfHeight   = 0.f;
      float         level        = 0.f;
      float         defaultLevel = 0.f;
      float         minLevel     = 0.f;
      float         maxLevel     = 0.f;
      float         viscosity    = 1.f;
      float         recoveryRate = 25.f;
      Tempest::Vec3 flow         = {};
      bool          persistent   = false;
      uint64_t      revision     = 1;
      uint32_t      ownerTag     = 0;
      };

    struct Port final {
      std::string   id;
      std::string   bodyId;
      Tempest::Vec3 pos        = {};
      float         radius     = 0.f;
      float         rate       = 0.f;
      Tempest::Vec3 flow       = {};
      bool          enabled    = true;
      bool          persistent = false;
      uint32_t      ownerTag   = 0;
      };

    struct Sample final {
      bool          insideHoriz = false;
      bool          submerged   = false;
      float         floorY      = 0.f;
      float         surfaceY    = 0.f;
      float         depth       = 0.f;
      float         viscosity   = 1.f;
      Tempest::Vec3 flowCmS     = {};
      size_t        bodyIndex   = kInvalidBodyIndex;
      };

    struct ChangedAabb final {
      Tempest::Vec3 minCm = {};
      Tempest::Vec3 maxCm = {};
      };

    void clear();
    void setBodiesAndPorts(std::vector<Body> bodies, std::vector<Port> sources, std::vector<Port> sinks);

    void step(float dtSec);

    Sample sample(const Tempest::Vec3& posCm) const;
    Sample surfaceAt(float xCm, float yCm, float zCm, float stepHeightCm) const;
    bool   mayMeet(float xCm, float zCm, float minYCm) const;
    bool   overlapsAabb(const Tempest::Vec3& minCm, const Tempest::Vec3& maxCm) const;
    bool   overlapsChangedAabb(uint64_t sinceGlobalRevision, const Tempest::Vec3& minCm, const Tempest::Vec3& maxCm) const;
    void   collectChangedBoundsSince(uint64_t sinceGlobalRevision, std::vector<ChangedAabb>& out) const;

    const Body* findBody(std::string_view id, std::optional<uint32_t> ownerTag = std::nullopt) const;
    Body*       findBody(std::string_view id, std::optional<uint32_t> ownerTag = std::nullopt);
    const Port* findSource(std::string_view id, std::optional<uint32_t> ownerTag = std::nullopt) const;
    Port*       findSource(std::string_view id, std::optional<uint32_t> ownerTag = std::nullopt);
    const Port* findSink(std::string_view id, std::optional<uint32_t> ownerTag = std::nullopt) const;
    Port*       findSink(std::string_view id, std::optional<uint32_t> ownerTag = std::nullopt);

    bool setBodyLevel(std::string_view id, float level,
                      std::optional<bool> persistent = std::nullopt,
                      std::optional<uint32_t> ownerTag = std::nullopt);
    bool setBodyFlow(std::string_view id, const Tempest::Vec3& flow,
                     std::optional<bool> persistent = std::nullopt,
                     std::optional<uint32_t> ownerTag = std::nullopt);
    bool setBodyViscosity(std::string_view id, float viscosity,
                          std::optional<bool> persistent = std::nullopt,
                          std::optional<uint32_t> ownerTag = std::nullopt);
    bool setPortState(bool isSink, std::string_view id,
                      std::optional<bool> enabled,
                      std::optional<float> rate,
                      std::optional<Tempest::Vec3> flow,
                      std::optional<float> radius,
                      std::optional<bool> persistent,
                      std::optional<uint32_t> ownerTag = std::nullopt);
    bool setSourceState(std::string_view id,
                        std::optional<bool> enabled,
                        std::optional<float> rate,
                        std::optional<Tempest::Vec3> flow,
                        std::optional<float> radius,
                        std::optional<bool> persistent,
                        std::optional<uint32_t> ownerTag = std::nullopt);
    bool setSinkState(std::string_view id,
                      std::optional<bool> enabled,
                      std::optional<float> rate,
                      std::optional<Tempest::Vec3> flow,
                      std::optional<float> radius,
                      std::optional<bool> persistent,
                      std::optional<uint32_t> ownerTag = std::nullopt);
    bool resetBody(std::string_view id, bool immediate = false,
                   std::optional<uint32_t> ownerTag = std::nullopt);

    const std::vector<Body>& bodies() const { return bodies_; }
    const std::vector<Port>& sources() const { return sources_; }
    const std::vector<Port>& sinks() const { return sinks_; }

    bool     bodyMayFlow(size_t bodyIdx) const noexcept;
    std::string_view bodyIdAt(size_t idx) const noexcept;

    bool     empty() const { return bodies_.empty(); }
    uint64_t revision() const { return revision_; }
    uint64_t structureRevision() const noexcept { return structureRevision_; }
    uint64_t revisionAt(const Tempest::Vec3& posCm) const;

  private:
    struct BodyDefaults final {
      float         viscosity = 1.f;
      Tempest::Vec3 flow      = {};
      };

    struct ActiveFlowPort final {
      Tempest::Vec3 pos        = {};
      float         radius     = 0.f;
      float         radSq      = 0.f;
      Tempest::Vec3 flow       = {};
      float         signedRate = 0.f;
      };

    struct BodyFlowIndex final {
      static constexpr size_t kGridDimXZ = 16;
      static constexpr size_t kGridDimY  = 8;
      std::vector<ActiveFlowPort> ports;
      std::vector<uint32_t>       globalIndices;
      std::vector<uint32_t>       cellOffsets;
      std::vector<uint32_t>       cellPortIds;
      Tempest::Vec3               minCm    = {};
      Tempest::Vec3               maxCm    = {};
      float                       invCellX = 0.f;
      float                       invCellY = 0.f;
      float                       invCellZ = 0.f;
      bool                        hasGrid  = false;
      };

    struct BodyCellBounds final {
      uint8_t cx0 = 0, cx1 = 0;
      uint8_t cy0 = 0, cy1 = 0;
      uint8_t cz0 = 0, cz1 = 0;
      bool    valid = false;
      };

    struct BodyBvhNode final {
      Tempest::Vec3 minCm       = {};
      Tempest::Vec3 maxCm       = {};
      float         minFloorY   = std::numeric_limits<float>::infinity();
      float         maxSurfaceY = -std::numeric_limits<float>::infinity();
      uint64_t      maxRevision = 0;
      uint32_t      parent      = UINT32_MAX;
      uint32_t      left        = 0;
      uint32_t      right       = 0;
      uint32_t      count       = 0;
      bool          hasActive   = false;
      };

    struct BodyLevelHistory final {
      static constexpr size_t kCap = 8;
      uint64_t rev[kCap]{};
      float    prevLevel[kCap]{};
      uint8_t  head      = 0;
      uint8_t  count     = 0;
      uint64_t oldestRev = 0;
      };

    static constexpr size_t kRevGridDimXZ = 16;
    static constexpr size_t kRevGridDimY  = 8;

    void          rebuildRevisionGrid();
    void          assignLeafBvhBounds(uint32_t nodeIdx);
    void          mergeInternalBvhNode(uint32_t nodeIdx);
    void          refitBvhNodeAndAncestors(size_t bodyIdx);
    void          refitAllBvhNodes();
    void          recordBodyLevelChange(size_t bodyIdx, uint64_t nextRev, float oldLevel);
    float         maxSurfaceSince(size_t bodyIdx, uint64_t sinceGlobalRevision) const;
    void          mixBodyRevision(size_t bodyIdx, uint64_t bodyRev);
    void          updateBodyRevision(size_t bodyIdx, uint64_t prevRev, uint64_t nextRev);
    void          updateBodyFlowFlag(size_t bodyIdx);
    Tempest::Vec3 computeFlowAt(size_t bodyIdx, const Tempest::Vec3& posCm) const;

    std::vector<Body>                bodies_;
    std::vector<BodyDefaults>        bodyDefaults_;
    std::vector<Port>                sources_;
    std::vector<Port>                sinks_;
    std::vector<size_t>              sourceBodyIndices_;
    std::vector<size_t>              sinkBodyIndices_;
    std::vector<std::vector<size_t>> bodySourceIndices_;
    std::vector<std::vector<size_t>> bodySinkIndices_;
    std::vector<uint8_t>             bodyMayFlow_;
    std::vector<BodyFlowIndex>       bodyFlowIndices_;
    std::vector<BodyCellBounds>      bodyCellBounds_;
    std::vector<uint64_t>            cellRevisions_;
    std::vector<BodyBvhNode>         bodyBvhNodes_;
    std::vector<uint32_t>            bodyBvhOrder_;
    std::vector<uint32_t>            bodyToBvhNode_;
    std::vector<BodyLevelHistory>    bodyLevelHistory_;
    Tempest::Vec3                    paddedMinCm_   = {};
    Tempest::Vec3                    paddedMaxCm_   = {};
    Tempest::Vec3                    bodyMinCm_     = {};
    Tempest::Vec3                    bodyMaxCm_     = {};
    float                            bodyGridInvX_  = 0.f;
    float                            bodyGridInvY_  = 0.f;
    float                            bodyGridInvZ_  = 0.f;
    bool                             hasBodyBounds_ = false;
    std::vector<double>              stepNetRates_;
    std::vector<uint8_t>             stepPersistentDrivers_;
    uint64_t                         revision_          = 0;
    uint64_t                         structureRevision_ = 0;
  };
