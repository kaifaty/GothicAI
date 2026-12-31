#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>
#include "asset/material.h"
#include "game/meleeimpact.h"

#include <functional>
#include <array>
#include <atomic>
#include <memory>
#include <span>
#include <vector>
#include <string>
#include <string_view>
#include <utility>

#include "physics/physics.h"
#include "physics/physicsdemand.h"
#include "physics/physicsnoise.h"
#include "physics/livewater.h"
#include "physics/waterimpact.h"
#include "physics/watervelocityfield.h"
#include "physics/charactervirtualdiagnostics.h"
#include <Jolt/Physics/Body/BodyID.h>

class Item;
class Npc;
class Interactive;
class PhysicVbo;
class PhysicMeshShape;
class Skeleton;
class HitZones;
class Ragdoll;
class Cloth;
struct ItemWakeStroke;
struct MeleeBladeSegment;
struct MeleeBodyCapsule;
struct MeleeShadowBody;
struct MeleeBladeContact;
class PhysicsHost;
class TerrainQueries;
namespace JPH { class PhysicsSystem; class GroupFilter; class JobSystem; }
namespace RagdollBrace { struct Contacts; }

class WaterfallStream;
class WaterMap;
class WaterVolumes;

struct CollisionBodyHistory;
struct CollisionStaticTriangle;
struct CollisionQueryResult;

class CollisionWorld final {
  public:
    explicit CollisionWorld(PhysicsHost* host = nullptr);
    PhysicsDemand demand;
    PhysicsHost* physicsHost() const { return host; }
    ~CollisionWorld();
    CollisionWorld(const CollisionWorld&) = delete;

    // Contact slop of broken pieces (C_Fragment, C_FragmentSmall), metres; everything else keeps Jolt's 2 cm.
    // At 2 cm resting 1.9 cm cut boards sat their whole thickness deep and left through one-sided terrain.
    static constexpr float fragmentPenetrationSlop = .005f;
    // Debris from this largest extent on (metres) stops a blade and blocks characters; smaller
    // pieces are passed (reports/physics/2026-11-destruction-bonds, second step).
    static constexpr float fragmentBlockSize = .5f;

    static float         toMeters(float v);
    static JPH::Vec3     toMeters(const Tempest::Vec3& v);
    static Tempest::Vec3 toCentimeters(JPH::Vec3Arg v);

    class DynamicBody;
    class CollisionBody {
      public:
        virtual ~CollisionBody();
        CollisionBody(const CollisionBody&) = delete;

        void                setObjMatrix(const Tempest::Matrix4x4& matrix);
        void                restoreTransform(const Tempest::Matrix4x4& matrix, bool sleeping);
        void                setPosition(const Tempest::Vec3& position);
        void                setScale(const Tempest::Vec3& scale);
        void                setShape(JPH::ShapeRefC shape);
        void                setPayload(void* pointer, int type);
        Tempest::Vec3       position() const;
        Tempest::Matrix4x4  matrix() const;
        void                getAabb(JPH::Vec3& min, JPH::Vec3& max) const;
        Tempest::Vec3       lowestPoint() const; // actual convex envelope, world centimetres
        float               mass() const; // kilograms; zero for non-dynamic bodies
        float               friction() const;
        bool                isMovable() const; // native dynamic or kinematic, including doors/lifts
        Tempest::Vec3        velocity() const; // centimetres/second
        Tempest::Vec3        angularVelocity() const; // world radians/second
        bool                isSleeping() const;
        bool                keepSleepingItem(const Tempest::Vec3& positionCm) const;
        void                retainForItemWake();
        // World-space newton seconds. Rejects non-dynamic, zero or nonfinite input.
        bool                addImpulse(const Tempest::Vec3& impulseNs, Npc* culprit = nullptr,
                                       const Tempest::Vec3* pointCm = nullptr);
        bool                addImpulseAtPoint(const Tempest::Vec3& impulseNs, const Tempest::Vec3& pointCm,
                                              Npc* culprit = nullptr);
        void                setVelocity(const Tempest::Vec3& velocityCm, const Tempest::Vec3& angularRadians);
        void                setBuoyancyShape(JPH::ShapeRefC shape); // unpadded envelope; native collision stays unchanged
        // Target submerged-volume fraction, independent of native push mass.
        // Zero uses physical density; a target above one makes the body sink.
        void                setBuoyancyFraction(float fraction);
        void                setNoiseProfile(ItemMaterial material, asset::MaterialGroup surface, std::string_view what);
        // A format 3 piece: one break shares `group` and its `filter` for life (fractureGroupFilter);
        // every hull of a compound piece keeps its own ground contacts (no manifold reduction).
        void                setFracturePiece(const JPH::GroupFilter* filter, uint32_t group, uint32_t piece);
        // The latest engine-known cause survives the short noise attribution
        // window and NPC destruction, until a new impulse replaces it.
        void                setTraceCulprit(Npc* culprit);
        const std::string&  traceCulprit() const;
        Tempest::Vec3       centerOfMass() const;
        bool                touchedByNpc() const { return npcContact.load(std::memory_order_relaxed); }

        int                 category() const { return categoryId; }
        int                 ptrType() const { return pointerType; }
        void*               payload() const { return pointer; }
        const JPH::Shape*    shape() const { return scaledShape.GetPtr(); }
        void                setLabel(std::string_view value);
        const std::string&  label() const;
        uint32_t            nativeId() const { return id.GetIndexAndSequenceNumber(); }
        bool                resident() const { return !id.IsInvalid(); }
        void                suspend();
        void                resume();
        struct Support {
          std::string key;
          Tempest::Matrix4x4 local=Tempest::Matrix4x4::mkIdentity();
          };
        bool restsOn(const CollisionBody& platform) const;
        const Support* support() const;
        void setSupport(const Support& link);
        using History = CollisionBodyHistory;
        History             history() const;
        void                restoreHistory(const History& state);

      private:
        struct Stored;
        struct DynamicsAux;
        struct LastTransform;
        DynamicsAux&        ensureDynamicsAux();
        CollisionBody(CollisionWorld& owner, JPH::ShapeRefC shape, int category);
        CollisionWorld*     owner = nullptr;
        std::unique_ptr<DynamicsAux>   aux;
        std::unique_ptr<Stored>        stored;
        std::unique_ptr<std::string>   debugLabel;
        std::unique_ptr<LastTransform> lastTransform;
        JPH::ShapeRefC      baseShape;
        JPH::ShapeRefC      scaledShape;
        std::shared_ptr<const PhysicMeshShape> meshOwner;
        const PhysicVbo*    mesh = nullptr;
        void*               pointer = nullptr;
        size_t              bodiesSlot = size_t(-1);
        size_t              movedLandscapeSlot = size_t(-1);
        JPH::BodyID         id;
        int                 categoryId = 0;
        JPH::Vec3           scale = JPH::Vec3::sOne();
        int                 pointerType = 0;
        std::atomic<bool>   npcContact{false};
        bool                dynamicBody = false;
        asset::MaterialGroup noiseSurface = asset::MaterialGroup::STONE;

      friend class CollisionWorld;
      friend class DynamicBody;
      friend class TerrainQueries;
      friend class TerrainObjects;
      friend Npc* noiseCulpritNpc(const CollisionBody& body, uint64_t step);
      friend struct CollisionBodyLazyContractAccess;
      };

    class DynamicBody final : public CollisionBody {
      private:
        DynamicBody(CollisionWorld& owner, JPH::ShapeRefC shape, float mass, int category);
        const float bodyMass;
        size_t      rigidSlot = size_t(-1);
        size_t      subRigidSlot = size_t(-1);
        size_t      dirtyItemRecoverySlot = size_t(-1);
        size_t      dirtyItemSyncSlot = size_t(-1);
        size_t      buoyancyPendingSlot = size_t(-1);
        size_t      buoyancyWetSlot = size_t(-1);
        uint64_t    itemSweepStep = 0;
        uint64_t    itemRecoveryVisitedStamp = 0;
        uint64_t    buoyancyVisitedStamp = 0;
        bool        itemRestValid = false;
        bool        itemSyncedSleeping = false;
        bool        buoyancyInitPending = true;
        bool        buoyancyPreserveSleep = false;
      friend class CollisionBody;
      friend class CollisionWorld;
      friend struct CollisionBodyLazyContractAccess;
      };

    using QueryResult = CollisionQueryResult;

    struct CharacterMoveResult {
      Tempest::Vec3 position = {}, velocity = {}, groundNormal = {}, groundVelocity = {};
      // Opposing, non-walkable world contact left unresolved by the stair pass.
      Tempest::Vec3 steepContactNormal = {};
      // Strongest opposing non-floor contact, including movable bodies and stairs.
      Tempest::Vec3 obstacleNormal = {};
      bool obstacleDynamic = false;
      bool grounded = false;
      bool steep = false;
      bool steepContact = false;
      bool supportMoved = false;
      };

    // Transient, feet-based walking controller. Nothing in this object is saved.
    class VirtualCharacter final {
      public:
        ~VirtualCharacter();
        CharacterMoveResult move(const Tempest::Vec3& displacement, uint64_t dt,
                                 float stepHeight, float maxSlope, float mass, Npc* culprit,
                                 bool limitStairAdvance = false, bool standing = false);
        CharacterMoveResult carry(uint64_t dt);
        void setPosition(const Tempest::Vec3& feet);
        void setDiagnosticsEnabled(bool enabled);
        bool diagnostics(CharacterVirtualDiagnostics& out) const;
        // Whatever the owner of the character wants to find by it.
        void  setUserPointer(void* p) { userPointer = p; }
        void* getUserPointer() const { return userPointer; }

      private:
        struct Impl;
        VirtualCharacter(CollisionWorld& owner, float radius, float height, const Tempest::Vec3& feet);
        bool staticSupportContact(JPH::BodyID& bodyId, JPH::SubShapeID& subShapeId, JPH::RVec3& position) const;
        std::unique_ptr<Impl> impl;
        void* userPointer = nullptr;
        friend class CollisionWorld;
        friend struct VirtualCharacterContractAccess;
      };

    std::unique_ptr<VirtualCharacter> createVirtualCharacter(float radius, float height, const Tempest::Vec3& feet);
    // A character a new body of debris appeared around passes that body until they separate.
    void passCharacterOverlaps(const CollisionBody& body);
    // Characters that stand on a body able to move, in no particular order.
    const std::vector<VirtualCharacter*>& dynamicSupportCharacters() const;

    void tick(uint64_t dt, bool deferCloth = false);
    void finishCloth();
    // Stage-0 cost probe. All entry points require JIVAT_MELEE_BENCH.
    void configureMeleeBench(int substeps);
    void updateMeleeBlade(const Npc* owner, const Tempest::Matrix4x4& hand, float lengthCm);
    void removeMeleeBlade(const Npc* owner);
    void measureMeleeBench(std::string path);
    void reportMeleeBench();
    void updateShadowBody(Npc* owner, const std::vector<MeleeBodyCapsule>& capsules);
    // Publishes a body bounded by boundShadowBody. An owner keeps its slot until
    // removeShadowBody; casts see the bodies in the order they were first published.
    // slotHint: the owner's slot from its last publication, checked before use.
    void updateShadowBody(Npc* owner, const MeleeShadowBody& body, size_t* slotHint = nullptr);
    static void boundShadowBody(MeleeShadowBody& body);
    void removeShadowBody(const Npc* owner);
    bool shadowBody(const Npc* owner, MeleeShadowBody& out) const;
    // Every published body in cast order (tests).
    std::vector<std::pair<const Npc*,MeleeShadowBody>> shadowBodies() const;
    // Pose time and the half-open active window use absolute game milliseconds.
    // forward: the attacker's facing; a wall met by a blade going back or up (the wind-up,
    // the follow-through) does not stop the swing. Zero: every wall stops it.
    void updateShadowBlade(const Npc* owner, uint64_t swingId,
                           const std::vector<MeleeBladeSegment>& segments, uint64_t timeMs,
                           double activeBeginMs, double activeEndMs, float walkableCos = .7f,
                           Tempest::Vec3 forward = {}, MeleeImpact::Weapon weapon = MeleeImpact::Weapon::OneHand);
    std::vector<MeleeBladeContact> takeShadowBladeContacts(const Npc* owner);
    void removeShadowBlade(const Npc* owner);
    void flushShadowBlades();
    // Pure capsule query in centimetres; infinity means no contact along the cast.
    float meleeBladeAdvance(const std::vector<MeleeBladeSegment>& blades, const std::vector<MeleeBodyCapsule>& target,
                            const Tempest::Vec3& direction, float maxAdvanceCm) const;
    void accountMeleeReachTime(float milliseconds);
    void setWaterSurfaceCallback(std::function<bool(const Tempest::Vec3&,float,float&)> callback);
    void setWaterVelocityField(std::shared_ptr<const WaterVelocityField> field);
    void setWaterVolumes(const WaterVolumes* volumes);
    // Rivers that carry bodies: the map's current and, near the camera, the solver's water. Either may be missing.
    void setRivers(std::shared_ptr<const WaterMap> map, std::shared_ptr<const LiveWater> live);
    // What the bodies in the water displace, one entry for a whole ragdoll.
    void displacedWater(const Tempest::Vec3& camera, std::vector<LiveWater::Body>& out) const;
    // In the water that stands at levelCm: sheets over and under it have their own currents.
    WaterVelocityField::Sample sampleWaterVelocity(const Tempest::Vec3& posCm, float levelCm) const;
    void setBuoyancyEnabled(bool enabled);
    struct FlowBody { uint64_t id; Tempest::Vec3 center, halfSize, velocity; };
    void setStreams(std::shared_ptr<WaterfallStream> value) { streams=std::move(value); }
    WaterfallStream* waterfall() const { return streams.get(); }
    const auto& flowBodies() const { return flowContacts; }
    std::vector<WaterImpact> takeWaterImpacts() { return std::exchange(waterImpacts,{}); }
    bool buoyancyEnabled() const;
    void setItemWakeEnabled(bool enabled);
    void setItemDeepestContactEnabled(bool enabled);
    void setRagdollBirthGuardEnabled(bool enabled);
    void setBodyImpactEnabled(bool enabled);
    bool itemWakeEnabled() const { return itemWake; }
    using ItemWake = std::function<size_t(const Tempest::Vec3&,const Tempest::Vec3&,std::span<const ItemWakeStroke>,size_t)>;
    void setItemWakeCallback(ItemWake callback);
    // A support is gone: what slept on it, with a body or without one, wakes from the next tick on. min, max: its bounds
    // with a little room above. Jolt itself wakes nobody when a body is removed.
    void releaseLoad(const Tempest::Vec3& min, const Tempest::Vec3& max);
    void wakeItemsInBounds(const Tempest::Vec3& min, const Tempest::Vec3& max, std::span<const ItemWakeStroke> way = {},
                           PhysicsDemand::Site site=PhysicsDemand::Site::current());
    struct WaterBodySnapshot {
      const CollisionBody* body = nullptr;
      const Ragdoll* ragdoll = nullptr;
      uint32_t bone = 0, nativeId = 0;
      float targetFraction = 0;
      Tempest::Matrix4x4 transform;
      Tempest::Vec3 worldBounds[2], collisionBounds[2], velocity;
      float mass = 0, density = 0, waterY = 0, submergedFraction = 0;
      bool sleeping = true, inWater = false;
      };
    std::vector<WaterBodySnapshot> waterBodySnapshot() const;
    void setBBox(JPH::Vec3Arg min, JPH::Vec3Arg max);
    TerrainQueries* terrainQueries() const { return terrain.get(); }
    void setItemHitCallback(std::function<void(Item&, asset::MaterialGroup, float impulse, float mass)> f);
    void setPhysicsNoiseEnabled(bool enabled);
    bool physicsNoiseEnabled() const;
    void setPhysicsNoiseCallback(std::function<void(const PhysicsNoise&)> callback);
    // Whole collision-pair normal momentum (Ns), deferred until native workers
    // finish. Excludes walking/living rig contact; noise retains solver impulse.
    void setBodyImpactCallback(std::function<void(CollisionBody&,float,const Tempest::Vec3&,std::string_view)> callback);
    void emitPhysicsNoise(const PhysicsNoise& noise);

    // BodyInterface updates the broad phase immediately when a body moves.
    void updateAabbs() const {}
    void touchAabbs() const {}

    // Sorted fractions of every face the segment crosses, and nothing else about
    // them. Stops once out is full: a full buffer means "that many or more".
    size_t rayCastFractions(const Tempest::Vec3& from, const Tempest::Vec3& to, uint32_t mask, bool backfaces,
                            std::span<float> out, PhysicsDemand::Site site=PhysicsDemand::Site::current()) const;

    struct FloorHitCache {
      static constexpr uint8_t MaxFaceVerts = 8;
      Tempest::Vec3 from = {};
      float         maxDy = 0.f;
      JPH::BodyID   bodyId;
      const void*   shape = nullptr;
      uint64_t      epoch = 0;
      double        bodyPos[3] = {};
      float         bodyRot[4] = {};
      float         planeRef[3] = {};
      float         planeNormal[3] = {};
      float         edgeX[MaxFaceVerts] = {};
      float         edgeZ[MaxFaceVerts] = {};
      float         edgeNx[MaxFaceVerts] = {};
      float         edgeNz[MaxFaceVerts] = {};
      uint8_t       faceEdgeCount = 0;
      bool          valid = false;
      };
    bool hasFloorBelowCached(const Tempest::Vec3& from, float maxDy, uint32_t mask, FloorHitCache& cache) const;
    bool hasFloorBelowCachedWithSupport(const Tempest::Vec3& from, float maxDy, uint32_t mask, FloorHitCache& cache,
                                        const VirtualCharacter* support) const;

    // Accepted capsule contacts: support, outward normal, world point and support point velocity (cm/s).
    using CapsuleContact = std::function<void(CollisionBody*,const Tempest::Vec3&,const Tempest::Vec3&,const Tempest::Vec3&)>;
    bool hasCollision(const JPH::Shape* shape, const Tempest::Vec3& center, Tempest::Vec3& normal, Interactive*& vob,
                      const CapsuleContact& contact = {}) const;
    // An upright capsule of this height on `feet` touches nothing solid; loose Items, debris and people do not count.
    bool hasRoom(const Tempest::Vec3& feet, float radius, float height) const;
    bool capsuleBlockEmpty(const JPH::Shape& shape, const Tempest::Vec3& firstCenter, const Tempest::Vec3& lastCenter) const;

    // Diagnostic: every contact of the body's own shape at its current pose,
    // including separated ones within marginCm. Depth is positive when penetrating.
    struct NativeTriangle {
      bool valid = false;
      uint32_t nativeSubShapeId = uint32_t(-1), sourceTriangle = uint32_t(-1);
      Tempest::Vec3 normal, vertices[3];
      float edgesCm[3] = {};
      };
    struct Overlap {
      CollisionBody*        body = nullptr;
      int                   category = 0;
      float                 depth = 0; // centimetres
      Tempest::Vec3         axis = {}; // unit direction that moves the other body out
      Tempest::Vec3         point1 = {}, point2 = {}; // world centimetres
      asset::MaterialGroup material = asset::MaterialGroup::UNDEFINED;
      const char*           sector = nullptr;
      NativeTriangle        triangle;
      };
    std::vector<Overlap> overlaps(const CollisionBody& body, float marginCm, uint32_t mask, bool triangles = false,
                                  PhysicsDemand::Site site=PhysicsDemand::Site::current()) const;
    struct ItemSweepTrace {
      uint64_t nativeStep = 0;
      uint32_t itemBodyId = uint32_t(-1), bodyId = uint32_t(-1);
      int category = 0;
      bool tested = false, hit = false, triggered = false;
      std::string status;
      Tempest::Vec3 from, to, point, normal;
      float fraction = 1.f, beforeCm = 0, afterCm = 0;
      NativeTriangle triangle;
      };
    struct ItemSolverContact {
      uint64_t nativeStep = 0;
      uint32_t itemBodyId = uint32_t(-1), bodyId = uint32_t(-1);
      bool persisted = false;
      Overlap contact;
      };
    void setItemTraceTarget(const Item* item);
    std::vector<ItemSweepTrace> takeItemSweepTrace();
    std::vector<ItemSolverContact> takeItemSolverContacts();

    // Bench-only narrow-phase snapshot at the native parts' current poses.
    // Unlike contact callbacks, this also includes sleeping rigs and supports.
    struct RagdollContact {
      size_t               bone = size_t(-1);
      uint32_t             partBodyId = uint32_t(-1), supportBodyId = uint32_t(-1);
      CollisionBody*       body = nullptr;
      int                  category = 0;
      bool                 sleeping = false;
      float                depth = 0; // centimetres; negative means separation
      Tempest::Vec3        axis, point1, point2; // axis moves support out of part
      float                sourceDistance = -1; // actual source triangle, centimetres
      Tempest::Vec3        sourcePoint;
      uint32_t             sourceTriangle = uint32_t(-1);
      };
    std::vector<RagdollContact> ragdollContacts(const Ragdoll& rig, float marginCm) const;

    std::unique_ptr<CollisionBody> addCollisionBody(JPH::ShapeRefC shape, const Tempest::Matrix4x4& matrix, float friction,
                                                   int category, bool movable = false, bool sensor = false,
                                                   const PhysicVbo* mesh = nullptr, bool suspended = false);
    // Publish the resident terrain as one body. All replacement shapes must
    // address the same source triangles in mesh, which outlives the body.
    std::unique_ptr<CollisionBody> addChunkedLandscape(JPH::ShapeRefC shape, const PhysicVbo& mesh, float friction);
    std::unique_ptr<DynamicBody> addDynamicBody(JPH::ShapeRefC shape, const Tempest::Matrix4x4& matrix, float friction, float mass,
                                               int category = 6, bool startSleeping = false, bool suspended = false);
    // Leaves Jolt's body ID allocation (free list order, sequence numbers) as
    // `count` bodies created and then destroyed in creation order would. The
    // placeholder bodies never enter the broadphase. Jolt orders contacts and
    // active bodies by BodyID, so later bodies must receive the same IDs.
    void cycleBodyIds(size_t count);
    // A fresh native collision group for the pieces of one format 3 break.
    uint32_t newFractureGroup();
    // SHA-256 over every native body: ID (index and sequence), motion type,
    // layer, sensor, activity and full shape geometry (SaveWithChildren, shared
    // shapes once); pose, bounds and velocities too, except for animated
    // (kinematic) bodies.
    struct BodyDigest { std::string digest; size_t bodies = 0, active = 0; };
    BodyDigest bodyDigest() const;
    std::unique_ptr<Ragdoll> createRagdoll(const Skeleton& skeleton, const HitZones& zones,
                                         const Tempest::Matrix4x4* worldPose, size_t numBones,
                                         const Tempest::Matrix4x4& objectMatrix,
                                         const Tempest::Vec3& initialVelocity = {});
    std::unique_ptr<Ragdoll> createKinematicBody(const Skeleton& skeleton, const HitZones& zones,
                                               const Tempest::Matrix4x4* worldPose, size_t numBones,
                                               const Tempest::Matrix4x4& objectMatrix);
    size_t bodyCount() const;
    uint32_t activeRigidBodyCount() const;
    void visitActiveBodies(const std::function<void(CollisionBody&)>& f) const;
    JPH::Shape::Stats staticCollisionStats() const;
    float stepMilliseconds() const;
    uint64_t rayCount() const;
    uint64_t simulationStep() const;
    uint64_t geometryEpoch() const;
    void     bumpGeometryEpoch();
    uint64_t landscapeStaticEpoch() const;
    // Water and small things, which landscapeStaticEpoch leaves out.
    uint64_t occluderEpoch() const;
    bool     overlapsMovedLandscape(float x, float yTop, float yBot, float z, uint64_t since = 0) const;
    // Counts the moves behind overlapsMovedLandscape. An answer computed at move
    // N already knows them: ask only for the boxes that grew since.
    uint64_t landscapeMoves() const;
    bool     overlapsMovedLandscape(const Tempest::Vec3& from, const Tempest::Vec3& to, uint64_t since) const;
    void     setReadOnlyQueries(bool enabled, bool parallel = true);

    using StaticTriangle = CollisionStaticTriangle;
    // Bench-only snapshot of static collision geometry, never render meshes.
    // Water is exported separately from solid surfaces for depth filtering.
    // Returns body counts in category order. Kinematic objects are dump-only.
    std::array<size_t,4> staticTriangles(const std::function<void(const StaticTriangle&)>& output,
                                       bool includeKinematic = false) const;

    // Masks use 1u << DynamicWorld::Category. Normals keep the mesh's winding.
    // A ray that starts inside a convex body meets it at once, unless `solid` is false: then it leaves the body freely.
    QueryResult rayCast(const Tempest::Vec3& from, const Tempest::Vec3& to, uint32_t mask,
                        bool backfaces = false, std::vector<QueryResult>* all = nullptr,
                        const std::vector<const CollisionBody*>* excluded = nullptr,
                        const Ragdoll* excludedRig = nullptr, PhysicsDemand::Site site=PhysicsDemand::Site::current(),
                        bool solid = true) const;
    // Eye-only native hit classification. A removed/reused body ID is rejected by its sequence number.
    int navigationBodyCategory(JPH::BodyID body) const;
    QueryResult raySweep(const Tempest::Vec3& from, const Tempest::Vec3& to, float radius, uint32_t mask,
                         bool backfaces = false, PhysicsDemand::Site site=PhysicsDemand::Site::current()) const;

  private:
    struct Impl;
    void addBody(CollisionBody& body, const Tempest::Matrix4x4& matrix, float friction,
                 bool movable, bool sensor, float mass, bool startSleeping = false, bool removeInternalEdges = false,
                 bool suspended = false);
    void createBody(CollisionBody& body, const Tempest::Matrix4x4& matrix, float friction,
                    bool movable, bool sensor, float mass, bool startSleeping, bool removeInternalEdges, bool suspended);
    void addPlacements(std::vector<JPH::BodyID>& ids);
    void removePlacements(const std::vector<CollisionBody*>& leaving, std::vector<JPH::BodyID>& scratch);
    void registerBody(CollisionBody& body);
    void unregisterBody(CollisionBody& body);
    void removeBody(CollisionBody& body);
    void registerDynamic(DynamicBody& body);
    void markItemRecoveryDirty(DynamicBody& body);
    void unmarkItemRecoveryDirty(DynamicBody& body);
    void markItemSyncDirty(DynamicBody& body);
    void unmarkItemSyncDirty(DynamicBody& body);
    void markBuoyancyPending(DynamicBody& body);
    void unmarkBuoyancyPending(DynamicBody& body);
    void markBuoyancyWet(DynamicBody& body);
    void unmarkBuoyancyWet(DynamicBody& body);
    void drainItemActivationEvents(bool appendSweeps);
    struct BuoyancyBody;
    void restoreRagdollBuoyancy(Ragdoll& rig);
    bool queryWaterSurface(const Tempest::Vec3& centerCm, float bottomCm, float& surfaceCm) const;
    void prepareBuoyancy(std::vector<PhysicsNoise>& splashes);
    void applyBuoyancyStep(float seconds);
    void finishBuoyancy(float seconds);
    void stepMeleeBlades(float seconds, float fraction);
    void stepShadowBlades(float fraction, bool bodiesLocked = false);
    void sampleMeleeBench();
    void wakeItems();
    void wakeShadowItems();
    void wakeReleasedLoads();
    void recoverItems();
    void prepareItemSweeps();
    void recoverTunneledItems();
    void recoverItem(CollisionBody& body, const Tempest::Vec3& failedPosition);
    void fillMaterial(QueryResult& result, const JPH::Shape& shape, JPH::SubShapeID subShape) const;
    void fillRagdoll(QueryResult& result, JPH::BodyID body) const;
    JPH::PhysicsSystem& physicsSystem();
    JPH::JobSystem& jobSystem();
    friend class ClothContractDriver;
    friend class RagdollBraceContract;
    friend struct MeleeShadowContractAccess;
    friend struct CollisionBodyLazyContractAccess;
    friend struct VirtualCharacterContractAccess;
    // A braced rig's touches (collisionworld_brace.cpp); null stops them. Main thread, outside Update.
    void trackBraceContacts(uint32_t group, RagdollBrace::Contacts* contacts);
    uint32_t registerRagdoll(Ragdoll& body);
    void unregisterRagdoll(Ragdoll& body);
    struct RagdollBodySlot {
      Ragdoll* rig = nullptr;
      uint32_t bone = 0;
      uint8_t  sequence = 0;
      };
    void registerRagdollBodies(Ragdoll& body);
    void unregisterRagdollBodies(const Ragdoll& body);
    RagdollBodySlot findRagdollBody(JPH::BodyID id) const;
    std::vector<uint32_t> ragdollBirthGuardGroups(const Ragdoll& body) const;
    PhysicsHost* host = nullptr;
    std::unique_ptr<Impl> impl;
    friend class TerrainQueries;
    friend class TerrainObjects;
    std::unique_ptr<TerrainQueries> terrain;
    std::vector<CollisionBody*> bodies;
    std::vector<DynamicBody*> rigid;
    std::vector<DynamicBody*> rigidItems;
    std::vector<DynamicBody*> rigidFragments;
    std::vector<DynamicBody*> dirtyItemRecovery;
    std::vector<DynamicBody*> dirtyItemSync;
    std::vector<DynamicBody*> buoyancyPending;
    std::vector<DynamicBody*> buoyancyWet;
    std::vector<JPH::BodyID> itemSyncIds;
    uint64_t itemRecoveryVisitStamp = 0;
    uint64_t buoyancyVisitStamp = 0;
    bool lastPlacedMode = false;
    bool anyBuoyancyWet = false;
    std::vector<Ragdoll*> ragdolls;
    std::vector<RagdollBodySlot> ragdollBodyLookup;
    uint32_t nextRagdollGroup = 1;
    // Disjoint from ragdoll groups: a ragdoll's filter table drops equal IDs with another filter.
    uint32_t nextFractureGroup = 0x80000000u;
    std::function<void(Item&, asset::MaterialGroup, float, float)> hitItem;
    std::function<void(const PhysicsNoise&)> physicsNoise;
    std::function<void(CollisionBody&,float,const Tempest::Vec3&,std::string_view)> bodyImpact;
    std::function<bool(const Tempest::Vec3&,float,float&)> waterSurface;
    std::vector<FlowBody> flowContacts;
    std::vector<WaterImpact> waterImpacts; // since they were last taken
    std::shared_ptr<WaterfallStream> streams;
    std::shared_ptr<const WaterVelocityField> waterField;
    std::shared_ptr<const WaterMap> rivers;
    std::shared_ptr<const LiveWater> liveWater;
    const WaterVolumes* waterVolumes = nullptr;
    Cloth* cloth = nullptr;
    bool buoyancy = true;
    bool itemWake = true;
    ItemWake itemWakeCallback;
    size_t itemWakeCursor = 0;
    struct ReleasedLoad {
      Tempest::Vec3 min, max;
      int           tries = 0;
      };
    std::vector<ReleasedLoad> releasedLoads;
    size_t itemSweepCursor = 0;
    std::vector<std::pair<DynamicBody*,Tempest::Vec3>> itemSweeps;
    const Item* itemTraceTarget = nullptr;
    CollisionBody* itemSweepTraceBody = nullptr;
    size_t itemSweepTraceIndex = size_t(-1);
    std::vector<ItemSweepTrace> itemSweepTrace;
    size_t itemWakeQueries = 0, itemWakeCreated = 0, itemShadowWakeCursor = 0;
    JPH::Vec3 bboxMin = JPH::Vec3::sZero();
    float accumulatedTime = 0;
    friend class Ragdoll;
    friend class Cloth;
  };

static_assert(sizeof(CollisionWorld::CollisionBody) <= 176);

struct CollisionBodyHistory {
  std::string cause;
  uint32_t wake=0, noise=0, splash=0;
  bool touched=false;
  CollisionWorld::CollisionBody::Support support{};
  };

struct CollisionStaticTriangle {
  Tempest::Vec3 vertices[3]; // world metres, including the native shape's scale
  bool water = false;
  uint8_t category = 0; // 1 landscape, 2 static object, 3 water, 4 kinematic object
  };

struct CollisionQueryResult {
  bool                 hasHit = false;
  float                fraction = 1.f;
  Tempest::Vec3        point = {};
  Tempest::Vec3        normal = {};
  CollisionWorld::CollisionBody* body = nullptr;
  asset::MaterialGroup material = asset::MaterialGroup::UNDEFINED;
  const char*          sector = nullptr;
  Ragdoll*             ragdoll = nullptr;
  size_t               bone = size_t(-1);
  // Selected ray hit only; navigation resolves live native rigs without changing ragdoll/bone semantics.
  JPH::BodyID          nativeBodyId;
  uint32_t             sourceTriangle = uint32_t(-1);
  };
