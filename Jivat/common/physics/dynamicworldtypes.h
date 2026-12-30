#pragma once

#include "asset/worldmesh.h"
#include "physics/physicsdemand.h"

#include <Tempest/Matrix4x4>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct CharacterVirtualDiagnostics;
struct CollisionBodyHistory;
class DbgPainter;
class DynamicWorld;
struct FractureMesh;
class Interactive;
class Item;
class Npc;
struct NpcWalkCursor;
class ProtoMesh;
class Ragdoll;

// Query-only melee geometry. Positions and radii are world centimetres.
struct MeleeBladeSegment final {
  Tempest::Vec3 from, to, edgeNormal;
  float radiusCm = 2.f;
  };

struct MeleeBodyCapsule final {
  Tempest::Vec3 from, to;
  float radiusCm = 0;
  size_t bone = size_t(-1);
  uint8_t zone = 0;
  };

// A shadow body ready to publish: its capsules and their bounds in world metres.
// boundShadowBody fills the bounds; it touches no world, so it may run on a worker.
// A body with a non-finite capsule or a radius that is not positive is not valid:
// publishing it throws, as publishing those capsules always did. A nonzero serial
// names these exact capsules: a slot that holds the same serial is not copied again.
struct MeleeShadowBody final {
  std::vector<MeleeBodyCapsule> capsules;
  Tempest::Vec3 boundsMin, boundsMax;
  bool valid = false;
  uint64_t serial = 0;
  };

struct MeleeBladeContact final {
  Npc* npc = nullptr;
  size_t bone = size_t(-1);
  uint8_t zone = 0;
  Tempest::Vec3 point;
  Tempest::Vec3 normal;
  Tempest::Vec3 velocityCmS;
  asset::MaterialGroup material = asset::MaterialGroup::STONE;
  float bladeFraction = 0, speedCmS = 0, surfaceAngleDeg = 0;
  bool world = false;
  bool stopsSwing = false;
  bool windup = false;     // a wall met by a blade going back or up (wind-up, follow-through): passed
  uintptr_t movableVob = 0; // world contact with a movable vob body: its snapshot id, else zero
  uintptr_t fragment = 0;   // world contact with a body of debris: that native body, else zero
  uint64_t step = 0;
  };

// Handles and query results stored by game objects. Their owner and the
// native bodies stay opaque until a caller needs the world implementation.
class DynamicWorldTypes final {
  private:
    friend class DynamicWorld;
    struct BodyData;
    struct BBoxShape;
    struct NpcBody;

  public:
    enum MoveCode : uint8_t {
      MC_Fail,
      MC_OK,
      MC_Skip,
      MC_Partial,
      };

    struct CollisionTest {
      Tempest::Vec3 partial = {};
      Tempest::Vec3 normal  = {};
      bool          preFall = false;

      Interactive*  vob     = nullptr;
      Npc*          npc     = nullptr;
      float         npcCol  = 0;
      bool          landCol = false;
      bool          trackBodyImpact = false;
      Tempest::Vec3 bodyImpactVelocity = {}; // incoming cm/ms
      float         bodyImpactSpeed = 0; // largest incoming relative normal speed, cm/ms
      };

    struct NpcItem {
      public:
        NpcItem()=default;
        NpcItem(DynamicWorld* owner, NpcBody* obj):owner(owner),obj(obj){}
        NpcItem(NpcItem&& it):owner(it.owner),obj(it.obj){it.obj=nullptr;}
        ~NpcItem();

        NpcItem& operator = (NpcItem&& it){
          std::swap(owner,it.owner);
          std::swap(obj,it.obj);
          return *this;
          }

        // Graph movement can update the saved placement while its collision body is absent.
        void  setPosition(const Tempest::Vec3& pos, bool keepSuspended = false);
        Tempest::Vec3 position() const;
        bool  canHoldMovingPlacement() const;
        bool  isWalkFrozen() const;
        bool  publishWalkIndex();
        void  setWalkCursor(const NpcWalkCursor* cursor);
        bool  hasBody() const;
        bool  bodySuspended() const;
        // Unlike a sleeping actor, a logical actor cannot be woken by a query.
        void  setLogical(bool logical);
        bool  isLogical() const;
        bool  collisionRequested() const;
        void  suspendBody();
        void  resumeBody(PhysicsDemand::Site site=PhysicsDemand::Site::current());

        void  setRotation(float a);

        void  setScale(const Tempest::Vec3& sz);

        void  debugDraw(DbgPainter& p) const;

        void  setEnable(bool e);
        bool  isEnabled() const;
        void  setUserPointer(void* p);

        auto  center()  const -> Tempest::Vec3;
        float centerY() const;
        auto  centerAsym()  const -> Tempest::Vec3;
        float groundOffset() const;
        float radiusXZ() const;
        // Read-only dimensions of the landscape-query capsule, centimetres.
        float capsuleRadius() const;
        float capsuleHeight() const;

        bool  testMove(const Tempest::Vec3& to, CollisionTest& out, bool groupWorldQueries=false);
        bool  testMove(const Tempest::Vec3& to, const Tempest::Vec3& from, CollisionTest& out, bool groupWorldQueries=false);
        // Boolean-only trial. Share the failed substep only within one side-angle search.
        bool  testSideMove(const Tempest::Vec3& to, int& blockedStep);
        struct MoveWorldPrefetch {
          uint64_t      epoch = 0;
          Tempest::Vec3 from{};
          Tempest::Vec3 to{};
          int           count = 0;
          int           firstWorldHitStep = 0;
          Tempest::Vec3 hitNormal{};
          Interactive*  hitVob = nullptr;
          bool          valid = false;
          bool          worldClear = false;
          bool          hasHitAtStep = false;
          };
        // Thread-safe read-only static-world pre-query for tryMove(to, out).
        void  prefetchMove(const Tempest::Vec3& to, MoveWorldPrefetch& out) const;
        auto  tryMove (const Tempest::Vec3& to, CollisionTest& out, const MoveWorldPrefetch* prefetch = nullptr) -> MoveCode;
        bool  hasFloorBelow(const Tempest::Vec3& feet) const;

        struct VirtualMoveResult {
          Tempest::Vec3 position = {}, velocity = {}, groundNormal = {}, groundVelocity = {};
          Tempest::Vec3 steepContactNormal = {};
          Tempest::Vec3 obstacleNormal = {};
          Npc* obstacleNpc = nullptr;
          bool obstacleDynamic = false;
          CollisionTest collision;
          float advancementRatio = 1.f;
          bool grounded = false;
          bool steep = false;
          bool steepContact = false;
          bool blocked = false;
          bool supportMoved = false;
          };
        // Walking only: displacement in cm, dt in ms, slope in radians, mass in kg.
        VirtualMoveResult moveVirtual(const Tempest::Vec3& displacement, uint64_t dt,
                                      float stepHeight, float maxSlope, float mass, Npc* culprit = nullptr,
                                      bool limitStairAdvance = false, bool bounceOnSteepContact = false,
                                      bool standing = false);
        VirtualMoveResult carryVirtual(uint64_t dt, Npc* culprit = nullptr);
        void resetVirtual();
        void setVirtualDiagnosticsEnabled(bool enabled);
        bool virtualDiagnostics(CharacterVirtualDiagnostics& out) const;

        bool  hasCollision() const;

        struct GetupPlace {
          Tempest::Vec3 at;
          bool          floor = false; // something solid under the body
          bool          room  = true;  // for a standing one at this place
          };
        // `tall`: how high the one who stands is seen, more than the body of the movement (125 cm of a man)
        GetupPlace getupPlace(const Tempest::Vec3& pelvis, float stepHeight, float tall=0.f) const;
        Tempest::Vec3 getupAside(const Tempest::Vec3& at, const std::vector<Tempest::Vec3>& limbs, float stepHeight,
                                 float tall=0.f) const;

      private:
        DynamicWorld*       owner  = nullptr;
        NpcBody*            obj    = nullptr;

        auto  implTryMove    (const Tempest::Vec3& to, const Tempest::Vec3& pos0, CollisionTest& out, bool groupWorldQueries=false,
                              int* blockedStep=nullptr, bool stopOnFirstHit=false,
                              const MoveWorldPrefetch* prefetch=nullptr) -> MoveCode;
        void  implSetPosition(const Tempest::Vec3& pos);
        VirtualMoveResult implMoveVirtual(const Tempest::Vec3& displacement, uint64_t dt,
                                         float stepHeight, float maxSlope, float mass, Npc* culprit, bool carry,
                                         bool limitStairAdvance = false, bool bounceOnSteepContact = false,
                                      bool standing = false);

      friend class DynamicWorld;
      };

    struct Item {
      public:
        Item()=default;
        Item(DynamicWorld* owner, BodyData* obj):owner(owner),obj(obj){}
        Item(Item&& it):owner(it.owner),obj(it.obj){ it.obj=nullptr; }
        ~Item();

        Item& operator = (Item&& it){
          std::swap(owner,it.owner);
          std::swap(obj,  it.obj);
          return *this;
          }

        void setObjMatrix(const Tempest::Matrix4x4& m);
        void setAttachmentMatrix(const Tempest::Matrix4x4& m);
        void setItem(::Item* it);
        void bindEntity(std::string key);
        void bindPlatform(std::string key,const Tempest::Matrix4x4& pose);
        void setInteractive(Interactive* it);
        void setPayloadPtr(void* ptr);
        bool isEmpty() const { return obj==nullptr; }
        uint32_t nativeId() const; // Jolt index and sequence; 0xFFFFFFFF without a body
        float mass() const; // kilograms; zero for empty/static/kinematic handles
        Tempest::Matrix4x4 matrix() const;
        Tempest::Vec3 position() const;
        void restorePhysics(const Tempest::Matrix4x4& matrix, bool sleeping,
                            const Tempest::Vec3& velocity = {}, const Tempest::Vec3& angular = {});
        Tempest::Vec3 velocity() const; // centimetres/second; zero without dynamics
        Tempest::Vec3 angularVelocity() const; // world radians/second; zero without dynamics
        bool isSleeping() const;
        void retainForItemWake();
        bool touchedByNpc() const;
        CollisionBodyHistory history() const;
        void restoreHistory(const CollisionBodyHistory& state);
        // World-space newton seconds (kg * metres/second), with native wake.
        bool addImpulse(const Tempest::Vec3& impulseNs, Npc* culprit = nullptr);
        void setTransformCallback(std::function<void(const Tempest::Matrix4x4&)> callback);
        std::shared_ptr<const FractureMesh> fractureMesh() const;
        bool isBroken() const;
        // Preload GPU geometry with fractureMesh() before installing this.
        void setFractureCallback(std::function<void(bool,const std::vector<Tempest::Matrix4x4>&)> callback);

      private:
        DynamicWorld*       owner  = nullptr;
        BodyData*           obj    = nullptr;
      friend class DynamicWorld;
      };

    struct RayLandResult {
      Tempest::Vec3           v={};
      Tempest::Vec3           n={};
      asset::MaterialGroup   mat    = asset::MaterialGroup::UNDEFINED;
      bool                    hasCol = false;
      float                   hitFraction = 0;

      const char*             sector = nullptr;
      Interactive*            vob    = nullptr;
      void*                   uptr   = nullptr;
      };

    struct RayWaterResult {
      float               wdepth  = 0.f;
      bool                hasCol = false;
      };

    struct RayCamResult {
      int                 waterCol = 0;
      };

    struct RayQueryResult : RayLandResult {
      Npc* npcHit = nullptr;
      };

    enum class NavigationHit : uint8_t { None, World, StaticVob, MovableVob, Npc, Water };
    struct NavigationRayResult {
      bool hasCol = false;
      Tempest::Vec3 point = {}, normal = {};
      NavigationHit kind = NavigationHit::None;
      };

    struct MovableVobPose {
      std::string placement;
      uint32_t zenId = uint32_t(-1);
      std::string visual;
      Tempest::Matrix4x4 origin, transform;
      bool broken = false;
      };

    struct BulletWorldHit {
      Tempest::Vec3          point = {}; // world centimetres
      Tempest::Vec3          normal = {}; // unit world normal, unchanged winding
      Tempest::Vec3          incoming = {}; // original flight segment, before any reflection
      asset::MaterialGroup material = asset::MaterialGroup::UNDEFINED;
      // Borrowed only for onWorldHit; game code owns the attachment lifetime.
      Ragdoll*              ragdoll = nullptr;
      size_t                bone = size_t(-1);
      Interactive*          vob = nullptr;
      std::shared_ptr<const MovableVobPose> movable;
      };

    struct BulletCallback {
      virtual ~BulletCallback()=default;
      virtual Npc* origin() const { return nullptr; }
      virtual void onStop(){}
      virtual void onMove(){}
      virtual void beforeTerrainChange(){}
      virtual void onCollide(asset::MaterialGroup matId){(void)matId;}
      virtual bool onCollide(Npc& other){(void)other; return true; }
      // Requests an attachment after a legacy world stop; never changes flight.
      virtual bool stopsAtWorldHit() const { return false; }
      virtual void onWorldHit(const BulletWorldHit& hit) { (void)hit; }
      virtual void onSpellWorldHit(const BulletWorldHit& hit) { onCollide(hit.material); }
      // an arrow aimed by hand: hits an npc where it is (its bones), not its box; from-to: this step
      virtual bool isPrecise() const { return false; }
      // whether that step meets the npc, and how far along it; changes nothing. distance comes as the whole step
      virtual bool meetsPrecise(Npc& other, const Tempest::Vec3& from, const Tempest::Vec3& to, float& distance) const {
        (void)other; (void)from; (void)to; (void)distance; return true; }
      virtual bool onCollidePrecise(Npc& other, const Tempest::Vec3& from, const Tempest::Vec3& to){(void)from; (void)to; return onCollide(other); }
      };

    struct BulletBody final {
      public:
        BulletBody(DynamicWorld* wrld, BulletCallback* cb);
        BulletBody(BulletBody&&);

        void  setSpellId(int spl);
        void  setTargetRange(float tgRange);

        void  setPosition  (const Tempest::Vec3& pos);
        void  setDirection (const Tempest::Vec3& dir);
        float pathLength() const;
        void  addPathLen(float v);

        float               speed()       const { return dirL; }
        float               targetRange() const { return tgRange; }
        Tempest::Vec3       position()    const { return pos; }
        Tempest::Vec3       direction()   const { return dir; }
        Tempest::Matrix4x4  matrix()      const;
        bool                isSpell()     const { return spl!=std::numeric_limits<int>::max(); }
        int                 spellId()     const { return spl; }

        void                addHit() { hitCnt++; }
        int                 hitCount()    const { return hitCnt; }

      private:
        DynamicWorld*       owner = nullptr;
        BulletCallback*     cb    = nullptr;

        Tempest::Vec3       pos={};

        Tempest::Vec3       dir={};
        float               dirL=0.f;
        float               totalL=0.f;
        int                 spl=std::numeric_limits<int>::max();
        int                 hitCnt  = 0;
        float               tgRange = 0;
        bool                worldStopped = false;

      friend class DynamicWorld;
      };

    struct BulletTrace {
      virtual ~BulletTrace()=default;
      virtual void forget(const BulletBody& body)=0;
      // NPC identity is opaque to physics; only the trace writer may inspect it.
      virtual void write(const BulletBody& body, BulletCallback* callback,
                         const char* phase, uint64_t dt, const void* npc=nullptr,
                         bool hasHit=false, float fraction=1.f,
                         Tempest::Vec3 hit={}, Tempest::Vec3 normal={}, unsigned material=0, unsigned category=0)=0;
      };

    struct BBoxCallback {
      BBoxCallback() = default;
      virtual ~BBoxCallback()=default;
      virtual void onCollide(BulletBody& other){(void)other;}
      };

    struct BBoxBody final {
      public:
        BBoxBody() = default;
        BBoxBody(DynamicWorld* wrld, BBoxCallback* cb, const asset::Aabb& bbox);
        BBoxBody(DynamicWorld* wrld, BBoxCallback* cb, const Tempest::Vec3& pos, float R);
        BBoxBody(BBoxBody&& other);
        ~BBoxBody();

        BBoxBody& operator=(BBoxBody&& other);

      private:
        DynamicWorld*       owner = nullptr;
        BBoxCallback*       cb    = nullptr;

        BBoxShape*          shape = nullptr;

      friend class DynamicWorld;
      };

    // The last answer for one sound. Valid until an end moves by more than
    // OcclusionMoveCm or something that stops sound changes on the way.
    struct OcclusionCache {
      Tempest::Vec3 from, to;
      uint64_t      landscape = 0; // 0: empty
      uint64_t      occluders = 0;
      uint64_t      moves = 0;
      float         value = 0.f;
      };

    struct PlacedItemCandidate {
      const Item* body = nullptr; // read by placedItemCensus; may be empty for placedItemCensusInputs
      bool mission = false;
      std::string_view visual = {};
      uint32_t zenId = uint32_t(-1);
      size_t instance = size_t(-1);
      // Inputs of addDynamicObj: the census key hashes these instead of a body,
      // so a cache hit needs neither the temporary body nor its item hull.
      const ProtoMesh* proto = nullptr;
      Tempest::Matrix4x4 transform = Tempest::Matrix4x4::mkIdentity();
      uint32_t material = 0; // script ItemMaterial; selects density and friction
      };
    struct PlacedItemCensusEntry {
      std::string disposition;
      float supportGapCm = std::numeric_limits<float>::infinity();
      float staticDepthCm = 0, furnitureDepthCm = 0, itemDepthCm = 0;
      int supportCategory = 0;
      std::string supportLabel;
      Tempest::Vec3 supportNormal = {};
      Tempest::Vec3 hullLowPointCm = {}, supportFaceNormal = {};
      float supportSlopeDeg = std::numeric_limits<float>::quiet_NaN();
      uint32_t supportZenId = uint32_t(-1);
      size_t supportItemIndex = size_t(-1);
      bool enabled = false;
      };

    // Native body digest for equivalence checks: see CollisionWorld::bodyDigest.
    // `owners` hashes each movable vob (ZEN-ID, visual, broken) with the IDs
    // of its body and query bodies.
    struct BodyDigest { std::string digest, owners; size_t bodies = 0, active = 0, movables = 0; };
  };
