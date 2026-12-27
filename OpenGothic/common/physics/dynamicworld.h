#pragma once

#include "asset/worldmesh.h"
#include "game/meleeimpact.h"
#include "physics/physicsnoise.h"
#include "physics/physicsdemand.h"
#include "physics/watervelocityfield.h"
#include "physics/charactervirtualdiagnostics.h"
#include "physics/navmesh.h"
#include "physics/fracture.h"
#include "physics/staticcollision.h"

#include <Tempest/Matrix4x4>
#include <cstdint>
#include <functional>
#include <memory>
#include <limits>
#include <vector>

class CollisionWorld;
struct CollisionBodyHistory;
struct CollisionStaticTriangle;
struct CollisionQueryResult;
class PhysicMeshShape;
struct StaticShape;
class PhysicVbo;
class ElementalField;
class PackedMesh;
class Skeleton;
class Bounds;
class HitZones;
class Ragdoll;
class ProtoMesh;

class PhysicsHost;
class TerrainQueries;
class TerrainWindow;
class WaterMap;
struct ChunkId;
struct NpcWalkCursor;
class Npc;
class Item;
class Interactive;
class DbgPainter;
class Serialize;
class SaveArchive;

class Cloth;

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

class DynamicWorld final {
  private:
    struct BodyData;
    struct WorldBodies;
    struct BBoxShape;
    struct NpcBody;
    struct NpcBodyList;
    struct BulletsList;
    struct BBoxList;
    struct MovableVobs;
    struct Stream;
    struct ItemHulls;
    struct ItemTrace;

  public:
    static constexpr float gravityMS   = 9.8f; // meters per second^2
    static constexpr float gravity     = gravityMS*100.f/(1000.f*1000.f); // centimeters per milliseconds^2
    static constexpr float bulletSpeed = 3; // centimeters per milliseconds
    static constexpr float spellSpeed  = 1; // centimeters per milliseconds
    static constexpr float characterItemRange = 300.f; // centimetres around the opt-in hero

    DynamicWorld(PhysicsHost *host, const asset::WorldMesh& mesh, const asset::WorldMesh* originalCloth = nullptr);
    // Static collision from a lazy input (staticcollision.h); no cache: the game's cache of host, if any.
    DynamicWorld(PhysicsHost *host, const StaticCollision::Input& input, const asset::WorldMesh* originalCloth,
                 const StaticCollision::Cache* cache);
    DynamicWorld(const DynamicWorld&)=delete;
    ~DynamicWorld();

    // The native world of these bodies: a program's own walking character (CollisionWorld::createVirtualCharacter)
    // moves among them. The game's characters go through NpcItem instead.
    CollisionWorld& collision() { return *world; }
    bool           movingTerrain() const { return stream!=nullptr; }
    TerrainWindow& terrainWindow();
    uint64_t streamedGeometryEpoch() const;
    // Missing coverage requests preparation. A caller that cannot defer must
    // prepare it before invoking the synchronous physics API.
    bool terrainReady(const Tempest::Vec3& from,const Tempest::Vec3& to,float marginCm=0) const;

    enum Category {
      C_Null      = 1,
      C_Landscape = 2,
      C_Water     = 3,
      C_Object    = 4,
      C_Ghost     = 5,
      C_Item      = 6,
      C_Ragdoll   = 7,
      C_LivingBody= 8,
      C_ActiveBody= 9,
      C_MovableVob = 10,
      C_MovableQuery = 11,
      C_SmallVobQuery = 12,
      C_Fragment = 13, // debris a character stops at: largest extent from CollisionWorld::fragmentBlockSize
      C_Cloth = 14,
      C_FragmentSmall = 15, // smaller debris: characters pass it, it never enters their queries
      };
    static constexpr uint32_t fragmentMask = (1u<<C_Fragment)|(1u<<C_FragmentSmall);
    static constexpr bool isFragment(int category) { return category==C_Fragment || category==C_FragmentSmall; }

    enum PtrType {
      P_Null,
      P_Item,
      P_Interactive,
      P_Editor,
      P_MovableVob,
      P_IceSlab,
      P_Fragment // a body of debris; the payload is its prop's BodyData
      };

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
        auto  tryMove (const Tempest::Vec3& to, CollisionTest& out, const MoveWorldPrefetch* prefetch = nullptr) -> DynamicWorld::MoveCode;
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
        GetupPlace getupPlace(const Tempest::Vec3& pelvis, float stepHeight) const;

      private:
        DynamicWorld*       owner  = nullptr;
        NpcBody*            obj    = nullptr;

        auto  implTryMove    (const Tempest::Vec3& to, const Tempest::Vec3& pos0, CollisionTest& out, bool groupWorldQueries=false,
                              int* blockedStep=nullptr, bool stopOnFirstHit=false,
                              const MoveWorldPrefetch* prefetch=nullptr) -> DynamicWorld::MoveCode;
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

    void setBulletTrace(BulletTrace* trace) { bulletTrace=trace; }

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

    PhysicsDemand& demand() const;
    using QuerySite = PhysicsDemand::Site;
    RayLandResult  landRay      (const Tempest::Vec3& from, float maxDy=0, QuerySite site=QuerySite::current()) const;
    // Down through props, furniture and items to the world mesh, the only geometry with room sector materials.
    RayLandResult  floorRay     (const Tempest::Vec3& from, float maxDy, QuerySite site=QuerySite::current()) const;
    RayLandResult  landSweep    (const Tempest::Vec3& from, float R, float maxDy, QuerySite site=QuerySite::current()) const;
    RayWaterResult waterRay     (const Tempest::Vec3& from, float stepHeight, QuerySite site=QuerySite::current()) const;
    RayCamResult   cameraRay    (const Tempest::Vec3& from, const Tempest::Vec3& to) const;

    RayLandResult  ray          (const Tempest::Vec3& from, const Tempest::Vec3& to, QuerySite site=QuerySite::current()) const;
    // Landscape and static objects only, with the surface normal for both (blood decals, physics stage 8 step 4c).
    RayLandResult  rayStatic    (const Tempest::Vec3& from, const Tempest::Vec3& to, QuerySite site=QuerySite::current()) const;
    // Bench camera only: retain world occlusion while looking past the selected
    // cloth object's own rigid attachments. Does not alter collision filters.
    RayLandResult  rayClothCamera(const Tempest::Vec3& from, const Tempest::Vec3& to,
                                 std::string_view ownVisual, const Tempest::Vec3* clothBounds,
                                 size_t& selfHits, std::string* blockedLabel = nullptr) const;
    RayLandResult  sweep        (const Tempest::Vec3& from, const Tempest::Vec3& to, float R, QuerySite site=QuerySite::current()) const;
    RayQueryResult rayNpc       (const Tempest::Vec3& from, const Tempest::Vec3& to, const Npc* except) const;
    // Physical Jolt hulls used by bodies, plus water and NPC rigs; no duplicate visual meshes.
    NavigationRayResult navigationRay(const Tempest::Vec3& from, const Tempest::Vec3& to, const Ragdoll* ownRig) const;
    // where an arrow aimed by hand would stop flying straight from-to: the first npc 'hit' takes (it says
    // how far along, t), else the ground; v: the point
    RayQueryResult rayArrow     (const Tempest::Vec3& from, const Tempest::Vec3& to,
                                 const std::function<bool(Npc&,const Tempest::Vec3&,const Tempest::Vec3&,float&)>& hit) const;
    float          soundOclusion(const Tempest::Vec3& from, const Tempest::Vec3& to) const;
    // The last answer for one sound. Valid until an end moves by more than
    // OcclusionMoveCm or something that stops sound changes on the way.
    struct OcclusionCache {
      Tempest::Vec3 from, to;
      uint64_t      landscape = 0; // 0: empty
      uint64_t      occluders = 0;
      uint64_t      moves = 0;
      float         value = 0.f;
      };
    static constexpr float OcclusionMoveCm = 1.f;
    float          soundOclusion(const Tempest::Vec3& from, const Tempest::Vec3& to, OcclusionCache& cache) const;

    NpcItem        addGhostObj  (const Skeleton* src, bool logical=false);
    // Fresh-start floor replay (game/gamescript_startupfloor.h): NPC bodies created after this sequence number do not collide.
    // 0: all bodies collide.
    void           setNpcReplaySeq(uint32_t seq);
    float          npcMaxRadiusXZ() const;
    Item           addStaticObj (const PhysicMeshShape *src, const Tempest::Matrix4x4& m, std::string_view label = {},
                                  StaticShape* asset = nullptr);
    Item           addMovableObj(const PhysicMeshShape *src, const Tempest::Matrix4x4& m, std::string_view label = {});
    Item           addDynamicObj(const Tempest::Matrix4x4& pos, const Bounds& bbox, asset::MaterialGroup mat);
    Item           addDynamicObj(const Tempest::Matrix4x4& pos, const Bounds& bbox, asset::MaterialGroup mat,
                                  const ProtoMesh* proto, std::string_view visual, bool hulls = true);
    struct ItemHull {
      JPH::ShapeRefC shape, originalShape;
      std::vector<Tempest::Vec3> vertices; // hull vertices in visual-local centimetres
      std::string fallbackReason;
      float volume = 0.f, boundsVolume = 0.f; // cubic metres, before object scale
      float extraPaddingCm = 0.f; // collision padding beyond the base centimetre
      };
    const ItemHull& itemHullShape(const ProtoMesh& proto, std::string_view visual);
    // A placed-item census cache hit creates no census bodies; this keeps the
    // body IDs of everything created later identical to the live census path.
    void            cycleBodyIds(size_t count);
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
    // All handles must still have their authored poses. Decisions preserve the
    // input order and are made together, before any candidate body is removed.
    std::vector<PlacedItemCensusEntry> placedItemCensus(const std::vector<PlacedItemCandidate>& candidates) const;
    // Digest of everything placedItemCensus reads besides the static world:
    // candidate identity, the inputs its body is built from (pose, material,
    // mesh bounds and hull source vertices), and every movable vob body. It
    // reads no candidate body: hull/body construction and census rules are
    // covered by the build fingerprint. New builder files must be added to
    // cmake/PlacedCensusBuilder.cmake.
    std::string placedItemCensusInputs(const std::vector<PlacedItemCandidate>& candidates) const;
    Item           addMovableVob(const ProtoMesh& mesh, std::string_view visual, const Tempest::Matrix4x4& matrix,
                                 float massMultiplier, bool blocksWalking, std::string_view className = {},
                                 bool legacyCollision = true, uint32_t zenId = uint32_t(-1), std::string key = {},
                                 float massKg = 0);
    void           setMovableVobsEnabled(bool enabled);
    void           setFurniturePartsEnabled(bool enabled);
    bool           furniturePartsEnabled() const;
    void           setDestructionEnabled(bool enabled);
    void           setBuoyancyEnabled(bool enabled);
    float          waveHeight(Tempest::Vec3 pos) const;
    bool           waveSurface(Tempest::Vec3 pos,float& level) const;
    // The world's water, for every height query of this scene. Set while the world loads, before the first query.
    void           setWaterMap(std::shared_ptr<const WaterMap> map);
    void           setWaterVelocityField(std::shared_ptr<const WaterVelocityField> field);
    WaterVelocityField::Sample waterVelocityAt(const Tempest::Vec3& posCm) const;
    void           setItemWakeEnabled(bool enabled);
    void           setItemDeepestContactEnabled(bool enabled);
    void           setRagdollBirthGuardEnabled(bool enabled);
    bool           buoyancyEnabled() const;
    bool           destructionEnabled() const;
    Cloth&         cloth();
    const Cloth&   cloth() const;
    void           setClothEnabled(bool enabled);
    bool           clothEnabled() const;
    uint64_t       windPeriodMs() const;
    bool           windEnabled() const;
    uint64_t       geometryEpoch() const;
    uint64_t       landscapeStaticEpoch() const;
    bool           overlapsMovedLandscape(float x, float yTop, float yBot, float z) const;
    void           setReadOnlyQueries(bool enabled, bool parallel = true);
    struct ReadOnlyQueryScope final {
      DynamicWorld* world = nullptr;
      bool          parallel = true;
      explicit ReadOnlyQueryScope(DynamicWorld* w, bool parallel = true):world(w),parallel(parallel) {
        if(world!=nullptr) world->setReadOnlyQueries(true,parallel);
        }
      ~ReadOnlyQueryScope() {
        if(world!=nullptr) world->setReadOnlyQueries(false,parallel);
        }
      };
    // Called after the complete authored vob tree has installed its collisions.
    void           finalizeMovableVobs();
    double         movableVobValidationMilliseconds() const;
    bool           movableVobsEnabled() const;
    void           setPhysicsNoiseEnabled(bool enabled);
    bool           physicsNoiseEnabled() const;
    void           setPhysicsNoiseCallback(std::function<void(const PhysicsNoise&)> callback);
    void           saveDynamicGroups(SaveArchive& fout) const;
    void           loadDynamicGroups(SaveArchive& fin);
    // Absolute game minutes. Trace creation is recorded at the physics tick,
    // independently of which NPC happens to inspect the body.
    void           setTraceTime(int64_t minutes);
    // Hero position in world centimetres, used only to retire sleeping debris.
    void           setFragmentObserver(const Tempest::Vec3& position);
    bool           setMovableVobTransform(uint32_t zenId, const Tempest::Matrix4x4& matrix, Npc* culprit = nullptr);
    std::shared_ptr<const MovableVobPose> movableVobPose(uint32_t zenId) const;
    std::shared_ptr<const MovableVobPose> movableVobPose(std::string_view placement) const;
    std::shared_ptr<const MovableVobPose> rayMovableVob(const Tempest::Vec3& from, const Tempest::Vec3& to) const;
    // One animation's optimal hit frame: each first-contact body takes damage once.
    // `struck`, when given, holds the snapshot ids this swing already struck: they are
    // skipped, and every body struck here is appended.
    size_t         meleeMovableVobs(const Tempest::Vec3& origin, const Tempest::Vec3& forward,
                                    float rangeCm, float weaponDamage, float strength, FractureRule::Melee kind,
                                    Npc* attacker = nullptr, std::vector<uintptr_t>* struck = nullptr);
    // A blow stopped by an intact destructible movable vob: the board takes that strike at
    // the contact point (same rule as the hit frame), once per swing per body.
    bool           meleeStoppedMovableVob(const MeleeBladeContact& contact, float weaponDamage, float strength,
                                          FractureRule::Melee kind, Npc* attacker, std::vector<uintptr_t>& struck);
    struct MovableVobSnapshot {
      uintptr_t          id = 0;
      uint32_t           zenId = uint32_t(-1);
      std::string        placement;
      std::string        visual, className, disposition;
      bool               blocksWalking = false, legacyCollision = true, enabled = false, sleeping = true, touchedByNpc = false;
      size_t             collisionParts = 1;
      float              mass = 0;
      float              hullVolume = 0, density = 0, massMultiplier = 1;
      asset::MaterialGroup material = asset::MaterialGroup::UNDEFINED;
      bool               destructible = false, broken = false;
      float              health = 0, maxHealth = 0, impactThreshold = 0;
      Tempest::Matrix4x4 transform, origin;
      Tempest::Vec3      velocity;
      Tempest::Vec3      localBounds[2];
      bool               trace = false, tilted = false;
      // Moved-prop appearance or, for broken props, the moment of destruction.
      int64_t            traceTime = -1;
      // Engine/save truth only; never serialize this field into npc_view.
      std::string        traceCulprit;
      };
    std::vector<MovableVobSnapshot> movableVobSnapshot() const;
    struct FragmentSnapshot {
      uintptr_t parentId = 0;
      uint32_t zenId = uint32_t(-1);
      size_t piece = 0;
      bool sleeping = true;
      Tempest::Matrix4x4 transform;
      Tempest::Vec3 velocity, angularVelocity;
      bool permanent = false;
      int64_t asleepSince = -1;
      float friction = 0;
      Tempest::Vec3 centerOfMass;
      // Bond group of the piece: pieces of one group share one native body (its pose, motion,
      // sleep, permanence and centre of mass). Without bonds it equals the piece.
      uint32_t bondGroup = 0;
      // The group's native body: MeleeBladeContact::fragment of a blow on it.
      uintptr_t body = 0;
      };
    // One entry per surviving piece, in piece order.
    std::vector<FragmentSnapshot> fragmentSnapshot() const;
    // Bench-only: the deepest native contact of one piece with landscape and static objects, centimetres.
    float fragmentGroundPenetration(uintptr_t parentId, size_t piece) const;
    // Bench-only: the first body of debris on a segment (FragmentSnapshot::body), zero without one;
    // `distance` gets the centimetres to it.
    uintptr_t fragmentRay(const Tempest::Vec3& from, const Tempest::Vec3& to, float* distance = nullptr) const;
    struct WaterBodySnapshot {
      uintptr_t id = 0, parentId = 0;
      const Ragdoll* ragdoll = nullptr;
      const ::Item* item = nullptr;
      uint32_t bone = 0;
      float targetFraction = 0;
      uint32_t zenId = uint32_t(-1);
      size_t piece = size_t(-1);
      int category = C_Null;
      std::string visual;
      Tempest::Matrix4x4 transform;
      Tempest::Vec3 worldBounds[2], collisionBounds[2], velocity;
      float mass = 0, density = 0, waterY = 0, submergedFraction = 0;
      bool sleeping = true, inWater = false;
      };
    std::vector<WaterBodySnapshot> waterBodySnapshot() const;
    struct ItemTraceContact {
      uint64_t nativeStep = 0;
      bool persisted = false;
      uint32_t bodyId = uint32_t(-1), zenId = uint32_t(-1);
      int category = C_Null;
      std::string visual;
      float depth = 0; // centimetres; positive means penetration
      Tempest::Vec3 normal, point, otherPoint; // normal moves the Item out
      bool triangle = false;
      uint32_t nativeSubShapeId = uint32_t(-1), sourceTriangle = uint32_t(-1);
      Tempest::Vec3 triangleNormal, triangleVertices[3];
      float triangleEdgesCm[3] = {};
      };
    struct ItemTraceSweep {
      uint64_t nativeStep = 0;
      uint32_t itemBodyId = uint32_t(-1), bodyId = uint32_t(-1);
      uint32_t nativeSubShapeId = uint32_t(-1), sourceTriangle = uint32_t(-1);
      int category = C_Null;
      bool tested = false, hit = false, triggered = false, triangle = false;
      std::string status;
      Tempest::Vec3 from, to, point, normal, triangleNormal, triangleVertices[3];
      float fraction = 1.f, beforeCm = 0, afterCm = 0, triangleEdgesCm[3] = {};
      };
    struct ItemTraceSample {
      uint64_t nativeStep = 0, nativeSteps = 0, index = 0;
      uint32_t bodyId = uint32_t(-1);
      float seconds = 0, stepSeconds = 0;
      bool beforeStep = true, active = false, sleeping = true;
      Tempest::Vec3 position, centerOfMass, velocity, bounds[2]; // cm and cm/s
      std::vector<ItemTraceContact> contacts, solverContacts;
      std::vector<ItemTraceSweep> recoverySweeps;
      };
    // Opt-in benchmark diagnostics at the ordinary native tick boundaries.
    // nativeSteps reports batching; a per-step scenario must keep it <= 1.
    bool startItemTrace(const ::Item& item);
    std::vector<ItemTraceSample> takeItemTrace();
    void stopItemTrace();
    void configureMeleeBench(int substeps);
    void updateMeleeBlade(const Npc* owner, const Tempest::Matrix4x4& hand, float lengthCm);
    void removeMeleeBlade(const Npc* owner);
    void measureMeleeBench(std::string path);
    void reportMeleeBench();
    void updateShadowBody(Npc* owner, const std::vector<MeleeBodyCapsule>& capsules);
    void updateShadowBody(Npc* owner, const MeleeShadowBody& body, size_t* slotHint = nullptr);
    static void boundShadowBody(MeleeShadowBody& body);
    void removeShadowBody(const Npc* owner);
    // The published body of owner, false when it has none (the slot check, tests).
    bool shadowBody(const Npc* owner, MeleeShadowBody& out) const;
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
    float meleeBladeAdvance(const std::vector<MeleeBladeSegment>& blades, const std::vector<MeleeBodyCapsule>& target,
                            const Tempest::Vec3& direction, float maxAdvanceCm) const;
    void accountMeleeReachTime(float milliseconds);
    struct RagdollSupport {
      size_t        bone = 0;
      uint32_t      partBodyId = uint32_t(-1), supportBodyId = uint32_t(-1);
      int           category = 0;
      bool          sleeping = false;
      float         depth = 0;
      Tempest::Vec3 axis, point1, point2;
      uintptr_t     parentId = 0;
      uint32_t      zenId = uint32_t(-1);
      size_t        piece = size_t(-1);
      std::string   visual, kind;
      bool          broken = false, visible = true;
      float         visibleDistance = -1;
      Tempest::Vec3 visiblePoint;
      uint32_t      sourceTriangle = uint32_t(-1);
      };
    // Native contacts, including sleeping parts, annotated with exact source
    // faces to distinguish real visible support from a convex hull's cavity.
    std::vector<RagdollSupport> ragdollSupports(const Ragdoll& ragdoll, float marginCm) const;
    // Diagnostic: what each movable hull touches or penetrates at its origin pose.
    struct MovableVobContact {
      std::string   other;      // visual of the other body, "landscape" for the world mesh
      uint32_t      otherZenId = uint32_t(-1);
      int           category = 0;
      bool          interactive = false;
      bool          below = false; // contacts under the hull: its support
      int           side = 0;      // 0 below, 1 above, 2..5 = +x,-x,+z,-z (direction into the other body)
      Tempest::Vec3 otherMin, otherMax; // world AABB, centimetres
      float         depth = 0;  // deepest contact, centimetres; positive = penetration
      size_t        count = 0;  // contact pairs (triangles)
      Tempest::Vec3 axis;       // axis of the deepest contact, moves the other body out
      Tempest::Vec3 point;      // deepest contact on the movable hull
      float         pointYMin = 0, pointYMax = 0; // contact heights on the hull
      std::string   material, sector;
      };
    struct MovableVobContacts {
      uint32_t      zenId = uint32_t(-1);
      std::string   visual, className;
      std::string   disposition;
      bool          enabled = false;
      float         mass = 0;
      Tempest::Vec3 position, hullMin, hullMax; // world centimetres
      std::vector<MovableVobContact> contacts;
      };
    std::vector<MovableVobContacts> movableVobContacts(float marginCm) const;
    // Diagnostic: wakes every movable body at rest, without any impulse.
    size_t         wakeMovableVobs();
    // callback returns a world-space impulse in newton seconds; target is the
    // centre of mass in world centimetres. Geometry occludes the blast, with the
    // target's own mesh excluded from the visibility query.
    size_t applyMovableVobImpulse(const Tempest::Vec3& center, float radius,
                                 const std::function<Tempest::Vec3(const Tempest::Vec3&,float)>& impulse,
                                 Npc* culprit = nullptr, const Tempest::Vec3* pointCm = nullptr);
    std::unique_ptr<Ragdoll> createRagdoll(const Skeleton& skeleton, const HitZones& zones,
                                          const Tempest::Matrix4x4* worldPose, size_t numBones,
                                          const Tempest::Matrix4x4& objectMatrix,
                                          const Tempest::Vec3& initialVelocity = {});
    std::unique_ptr<Ragdoll> createKinematicBody(const Skeleton& skeleton, const HitZones& zones,
                                               const Tempest::Matrix4x4* worldPose, size_t numBones,
                                               const Tempest::Matrix4x4& objectMatrix);

    BulletBody*    bulletObj(BulletCallback* cb);
    BBoxBody       bboxObj(BBoxCallback* cb, const asset::Aabb& bbox);
    BBoxBody       bboxObj(BBoxCallback* cb, const Tempest::Vec3& pos, float R);

    void           tick(uint64_t dt, bool deferCloth = false);
    void           finishCloth();

    struct PhysicsStats {
      float    stepMilliseconds = 0;
      size_t   bodies = 0;
      uint64_t rays = 0;
      };
    PhysicsStats physicsStats() const;
    // Native body digest for equivalence checks: see CollisionWorld::bodyDigest.
    // `owners` hashes each movable vob (ZEN-ID, visual, broken) with the IDs
    // of its body and query bodies.
    struct BodyDigest { std::string digest, owners; size_t bodies = 0, active = 0, movables = 0; };
    BodyDigest bodyDigest() const;
    struct StaticCollisionStats {
      size_t shapeBytes = 0, triangles = 0;
      };
    StaticCollisionStats staticCollisionStats() const;
    using StaticCollisionLoadStats = StaticCollision::Stats;
    const StaticCollisionLoadStats& staticCollisionLoadStats() const { return statics->stats; }
    bool staticCollisionSplit() const { return splitStaticTriangles; }
    uint64_t simulationStep() const;

    // Called explicitly by the runner; ordinary worlds never build a navmesh.
    NavMesh::Geometry navigationGeometry() const;
    // Static and kinematic collision snapshot, in native category order.
    std::array<size_t,4> navigationCollisionTriangles(
        const std::function<void(const CollisionStaticTriangle&)>& output) const;

    struct ElementalStats final {
      uint32_t iceSlabs     = 0u;
      uint32_t burningProps = 0u;
      uint32_t frozenProps  = 0u;
      uint32_t burnedBreaks = 0u;
      uint32_t frostBreaks  = 0u;
      uint64_t tickUs       = 0u;
      };
    void           tickElemental(ElementalField& field, float dtSec,
                                 const Tempest::Vec3& observerPos, bool hasObserver = true);
    void           clearElemental();
    void           releaseIceLoads();
    ElementalStats elementalStats() const;
    bool           isOnFrozenWater(const Tempest::Vec3& pos) const;

    void           deleteObj(BulletBody* obj);

    static float   materialFriction(asset::MaterialGroup mat);
    static float   materialDensity (asset::MaterialGroup mat);

    static float   rayBox(const Tempest::Vec3& orig, const Tempest::Vec3& dir, const float TMax,
                          const Tempest::Matrix4x4& obj, const Tempest::Vec3& min, const Tempest::Vec3& max,
                          const float padd = 0.f);
    static float   rayBox(const Tempest::Vec3& orig, const Tempest::Vec3& dir, const float TMax,
                          const Tempest::Vec3& min, const Tempest::Vec3& max,
                          const float padd = 0.f);

    std::string_view validateSectorName(std::string_view name) const;

  private:
    friend struct NpcBodyRayContract;
    friend struct WayHeightsContract;
    friend struct StaticCollisionProbe;
    friend class TerrainQueries;
    void enableStreaming();
    void updateSupport(BodyData& obj);
    void movePlatform(BodyData& obj,const Tempest::Matrix4x4& pose);
    void restoreSupport(BodyData& obj);
    void bindGroup(BodyData& obj,std::string key,bool platform);
    void prepareProjectilesForTerrainChange();
    void publishDynamics(ChunkId lo,ChunkId hi,const std::function<void()>& commit);
    void resetDynamics();
    void refreshTerrainObstacles();
    void updateIceSlabs();
    // False only where no water can lie above minY.
    bool mayMeetWater(float x, float z, float minY) const;
    friend class ClothBulletBenchDriver;
    void           moveBullet(BulletBody& b, const Tempest::Vec3& dir, uint64_t dt);
    CollisionQueryResult bulletObstacle(bool isSpell, const Tempest::Vec3& from, const Tempest::Vec3& to) const;
    RayWaterResult implWaterRay(const Tempest::Vec3& from, float stepHeight, uint32_t solidMask = 0) const;
    bool           hasCollision(const NpcItem &it, CollisionTest& out, bool worldEmpty=false);
    void           prepareMovableVobShape(BodyData& body);
    void           rebuildMovableVob(BodyData& body);
    bool           meleeEligible(const BodyData& body) const;
    bool           meleeStrike(BodyData& body, const Tempest::Vec3& direction, const Tempest::Vec3& point,
                               float weaponDamage, float strength, FractureRule::Melee kind, Npc* attacker);
    void           validateMovableVobs();
    void           syncMovableVob(BodyData& body);
    void           damageMovableVob(BodyData& body, float impulse, const Tempest::Vec3& point,
                                    FractureHit hit = FractureHit::Impact,
                                    std::string_view impactCulprit = {}, const Tempest::Vec3& direction = {});
    void           breakMovableVob(BodyData& body);
    // Remnants (dynamicworld_remnants.cpp): a blow on a group of several pieces, its break on the
    // next tick, and the blows of a stopped blade, an arrow and a spell's force.
    void           damageRemnant(BodyData& body, uint32_t group, float damage, float impulse, const Tempest::Vec3& point,
                                 FractureHit hit, const Tempest::Vec3& direction);
    void           breakRemnants(BodyData& body);
    void           breakRemnant(BodyData& body, uint32_t group);
    bool           meleeStoppedRemnant(const MeleeBladeContact& contact, float weaponDamage, float strength,
                                       FractureRule::Melee kind, Npc* attacker, std::vector<uintptr_t>& struck);
    // `fragment` is the native body (CollisionWorld::CollisionBody*): the prop and group of that live body
    // of debris and its piece count; remnantOf only for a remnant (several pieces).
    BodyData*      fragmentOf(uintptr_t fragment, uint32_t& group, size_t& pieces) const;
    BodyData*      remnantOf(uintptr_t fragment, uint32_t& group) const;
    void           arrowRemnant(uintptr_t fragment, const Tempest::Vec3& point, const Tempest::Vec3& direction, Npc* culprit);
    size_t         spellRemnants(BodyData& body, const Tempest::Vec3& center, float radius,
                                 const std::function<Tempest::Vec3(const Tempest::Vec3&,float)>& impulse,
                                 Npc* culprit, const Tempest::Vec3* pointCm);
    void           chooseLastingGroups(BodyData& body);
    void           emitBreakNoise(const BodyData& body, const Tempest::Vec3& center);
    void           syncFragments(BodyData& body);
    void           cleanupFragments(BodyData& body);
    std::unique_ptr<CollisionWorld>    world;
    std::unique_ptr<ItemTrace>         itemTrace;
    std::unique_ptr<Cloth>             clothWorld;
    PhysicsHost*                      host = nullptr;
    BulletTrace*                      bulletTrace = nullptr;
    bool                              splitStaticTriangles = true;
    std::unique_ptr<StaticCollision>   statics;
    std::unique_ptr<PhysicVbo>         originalClothMesh;
    std::unique_ptr<WorldBodies>       bodies;

    std::unique_ptr<NpcBodyList>       npcList;
    std::unique_ptr<BulletsList>       bulletList;
    std::unique_ptr<BBoxList>          bboxList;
    struct ElementalState;
    std::unique_ptr<MovableVobs>       movableVobs;
    std::shared_ptr<const WaterMap>    waterMap;
    std::unique_ptr<Stream>            stream;
    std::unique_ptr<ElementalState>    elemental;
    std::unique_ptr<ItemHulls>         itemHulls;
    int64_t                           traceTime = -1;
    Tempest::Vec3                     fragmentObserver;
    bool                              hasFragmentObserver = false;

    static const float                 worldHeight;
  };
