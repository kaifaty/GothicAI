#pragma once

#include "dynamicworld.h"
#include "collisionworld.h"
#include "convexparts.h"
#include "npccontactgrid.h"
#include "npcwalkcursor.h"
#include "terrainobjects.h"
#include "elementalfield.h"

#include <Tempest/Log>

#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstddef>
#include <limits>
#include <list>
#include <map>
#include <locale>
#include <sstream>
#include <unordered_map>

namespace DynamicWorldInternal {
constexpr uint32_t landscapeMask = (1u << DynamicWorld::C_Landscape) | (1u << DynamicWorld::C_Object) |
                                    (1u << DynamicWorld::C_MovableQuery);
constexpr uint32_t visualMask    = landscapeMask | (1u << DynamicWorld::C_SmallVobQuery);

struct FractureMotion {
  float hit = 150.f, falloff = 60.f, outward = 120.f, spin = 3.f, cap = 200.f;

  static FractureMotion load() {
    FractureMotion motion;
    const auto* env=std::getenv("JIVAT_FRACTURE_MOTION");
    if(env==nullptr || env[0]=='\0') return motion;
    const auto invalid=[](const std::string& entry, const char* reason) {
      Tempest::Log::e("Invalid JIVAT_FRACTURE_MOTION entry '",entry,"': ",reason,"; using defaults");
      return FractureMotion{};
      };
    std::istringstream entries(env);
    for(std::string entry;std::getline(entries,entry,',');) {
      std::istringstream field(entry);
      field.imbue(std::locale::classic());
      std::string key;
      float value=0;
      if(!std::getline(field,key,'=') || !(field>>value) || !(field>>std::ws).eof() ||
         !std::isfinite(value) || value<0.f)
        return invalid(entry,"expected key=value with a finite non-negative number");
      const auto first=key.find_first_not_of(" \t\r\n\f\v");
      if(first==std::string::npos) return invalid(entry,"missing key");
      key=key.substr(first,key.find_last_not_of(" \t\r\n\f\v")-first+1);
      if(key=="hit") motion.hit=value;
      else if(key=="falloff") {
        if(value==0.f) return invalid(entry,"falloff must be greater than zero");
        motion.falloff=value;
        }
      else if(key=="outward") motion.outward=value;
      else if(key=="spin") motion.spin=value;
      else if(key=="cap") motion.cap=value;
      else return invalid(entry,"unknown key");
      }
    return motion;
    }
  };

inline ItemMaterial impactMaterial(asset::MaterialGroup material) {
  switch(material) {
    case asset::MaterialGroup::METAL: return MAT_METAL;
    case asset::MaterialGroup::STONE: return MAT_STONE;
    case asset::MaterialGroup::WOOD:  return MAT_WOOD;
    default:                          return MAT_CLAY;
    }
  }

// Water displacement target of a prop's or a piece's wood (classless wood: solid wood).
float vobBuoyancyFraction(asset::MaterialGroup material, std::string_view className = {});
// The pieces of each bond group of one break, in piece order; groups by index.
std::vector<std::vector<uint32_t>> fractureMembers(const std::vector<uint32_t>& pieceGroup);
// The native body of one bond group of a break, in the parent's pose (dynamicworld_fragments.cpp).
std::unique_ptr<CollisionWorld::DynamicBody> addFragmentBody(CollisionWorld& world, const FractureMesh& mesh,
                                                             const std::vector<uint32_t>& members,
                                                             const Tempest::Matrix4x4& matrix, float parentMass,
                                                             asset::MaterialGroup parentMaterial, float parentFriction,
                                                             const std::string& visual, const JPH::GroupFilter* filter,
                                                             uint32_t breakGroup, uint32_t group, void* parent,
                                                             bool suspended=false);
// The motion of a new body of a break: the old body's motion at its centre of mass (`center` is the
// old one's), and the blow by point 6 of the bonds note: a single piece also gets the spin and,
// with `outward`, the push from the centre; a joined group only the decaying blow by its own centre
// of mass. A remnant's break has no outward push: its loose staves fall by their own weight.
void launchFragment(CollisionWorld::DynamicBody& fragment, const std::vector<uint32_t>& members, const FractureMotion& motion,
                    const Tempest::Vec3& center, const Tempest::Vec3& velocity, const Tempest::Vec3& omega,
                    const Tempest::Vec3& point, const Tempest::Vec3& direction, size_t version, bool outward = true);

inline double volumeScale(const Tempest::Matrix4x4& matrix) {
  const auto* m = matrix.data();
  return std::abs(double(m[0])*(double(m[5])*m[10]-double(m[9])*m[6])-
                  double(m[4])*(double(m[1])*m[10]-double(m[9])*m[2])+
                  double(m[8])*(double(m[1])*m[6]-double(m[5])*m[2]));
  }

}

using namespace DynamicWorldInternal;

struct DynamicWorld::MovableVobs {
  struct Part {
    const PhysicMeshShape* source = nullptr;
    Tempest::Matrix4x4    local;
    };
  struct Shape {
    JPH::ShapeRefC              hull;
    std::vector<Part>           parts;
    asset::MaterialGroup      material = asset::MaterialGroup::UNDEFINED;
    float                      friction = 0.f;
    bool                       hullAttempted = false;
    bool                       convexPartsAttempted = false;
    std::shared_ptr<const ConvexParts> convexParts;
    std::shared_ptr<const FractureMesh> fracture;
    };
  std::unordered_map<std::string,std::shared_ptr<Shape>> shapes;
  std::vector<BodyData*> bodies;
  std::vector<BodyData*> tracked;
  std::map<std::string,BodyData*,std::less<>> entities,platforms;
  std::vector<BodyData*> riders;
  std::vector<BodyData*> loose;
  uint32_t bodiesIterDepth = 0;
  uint32_t trackedIterDepth = 0;
  uint32_t ridersIterDepth = 0;
  uint32_t looseIterDepth = 0;
  bool bodiesDirty = false;
  bool trackedDirty = false;
  bool ridersDirty = false;
  bool looseDirty = false;
  uint64_t nextOrderIndex = 1;
  std::vector<MovableVobContacts> census;
  const FractureMotion fractureMotion = FractureMotion::load();
  const FractureBonds fractureBonds = FractureBonds::load();
  double validationMs = 0;
  bool finalized = false;
  bool enabled = true;
  bool furniturePartsEnabled = true;
  bool destructionEnabled = true;
  struct SlotIterGuard;
  void addBody(BodyData& obj);
  void removeBody(BodyData& obj) noexcept;
  void track(BodyData& obj);
  void untrack(BodyData& obj) noexcept;
  void insertRider(BodyData& obj);
  void eraseRider(BodyData& obj) noexcept;
  void insertLoose(BodyData& obj);
  void eraseLoose(BodyData& obj) noexcept;
  };

struct DynamicWorld::Stream {
  struct Entry {
    Stream* owner;
    BodyData& obj;
    uint64_t order;
    ChunkId lo{},hi{};
    JPH::AABox bounds;
    bool indexed=false;
    bool refreshBounds=true;
    uint64_t selection=0;
    ~Entry();
    bool update();
    void unlink();
    void suspend();
    void resume();
    };
  struct ByOrder {
    bool operator()(const Entry* a,const Entry* b) const;
    };
  using Entries=std::set<Entry*,ByOrder>;
  explicit Stream(DynamicWorld& scene):scene(scene) {}
  ~Stream();
  void changed(BodyData& obj);
  void refresh();
  void publish(std::span<const TerrainRange> next,const std::function<void()>& commit);
  void reset();
  DynamicWorld& scene;
  TerrainObjects::Cells<Entry> cells;
  Entries active;
  uint64_t nextOrder=0,selection=0;
  std::vector<TerrainRange> ranges;
  bool installed=false,dirty=false;
  };

struct DynamicWorldTypes::BodyData {
  using MovableVobs = DynamicWorld::MovableVobs;
  using Stream = DynamicWorld::Stream;
  std::string key;
  MovableVobs* registry=nullptr;
  bool platform=false;
  bool supportChecked=false;
  ~BodyData();
  std::unique_ptr<CollisionWorld::CollisionBody> body;
  std::unique_ptr<TerrainObjects::Entry> placement;
  std::unique_ptr<Stream::Entry> streamed;
  MovableVobs* movableOwner = nullptr;
  uint64_t movableOrderIndex = 0;
  static constexpr uint32_t InvalidSlot = UINT32_MAX;
  uint32_t bodySlot = InvalidSlot;
  uint32_t trackedSlot = InvalidSlot;
  uint32_t riderSlot = InvalidSlot;
  uint32_t looseSlot = InvalidSlot;
  uint32_t elementalSlot = InvalidSlot;
  DynamicWorld::ElementalState* elementalOwner = nullptr;
  uint64_t elementalVisitStamp = 0;
  bool isTracked() const noexcept { return trackedSlot != InvalidSlot; }
  std::shared_ptr<MovableVobs::Shape> movableShape;
  std::vector<std::unique_ptr<CollisionWorld::CollisionBody>> query;
  Tempest::Matrix4x4 origin, current;
  std::shared_ptr<MovableVobPose> pose = std::make_shared<MovableVobPose>();
  std::string visual, className;
  std::string disposition;
  float movableMass = 0.f, massMultiplier = 1.f, authoredMassKg = 0.f;
  bool blocksWalking = false, legacyCollision = true;
  bool wasSleeping = true;
  Tempest::Vec3 localBounds[2];
  bool trace = false, tilted = false;
  int64_t traceTime = -1;
  std::string traceCulprit;
  std::function<void(const Tempest::Matrix4x4&)> transformCallback;
  const FractureRule* fractureRule = nullptr;
  float health = 0, breakImpulse = 0;
  Tempest::Vec3 breakPoint, breakDirection;
  FractureHit breakHit = FractureHit::Impact;
  bool pendingBreak = false, fragmentsWereSleeping = true;
  float frostBrittle = 0.f;
  bool burnBreak = false;
  // One native body per bond group (reports/physics/2026-11-destruction-bonds): fragments,
  // their sleep time and permanence are per group, fragmentGroup maps each piece to its
  // group. Without bonds every piece is its own group, numbered as the piece.
  std::vector<std::unique_ptr<CollisionWorld::DynamicBody>> fragments;
  std::vector<int64_t> fragmentSleepTime;
  std::vector<bool> fragmentPermanent;
  std::vector<uint32_t> fragmentGroup;
  // Remnants, groups of several pieces, take blows again (second step of the bonds note): the
  // fate of every bond and, per group, the damage taken and a blow left for the next tick.
  struct Remnant {
    float damage = 0, impulse = 0;
    bool pending = false;
    FractureHit hit = FractureHit::Impact;
    Tempest::Vec3 point, direction;
    };
  std::vector<bool> fragmentBondBroken;
  std::vector<Remnant> fragmentRemnant;
  uint32_t fragmentCollisionGroup = 0;
  std::function<void(bool,const std::vector<Tempest::Matrix4x4>&)> fractureCallback;
  };

struct DynamicWorldTypes::BBoxShape {
  std::unique_ptr<CollisionWorld::CollisionBody> body;
  };

struct DynamicWorld::ElementalState {
  ~ElementalState();
  void activateProp(BodyData& obj);
  void eraseProp(BodyData& obj) noexcept;
  void clearActiveProps() noexcept;

  std::vector<ElementalField::FrozenCell> frozen;
  Tempest::Vec3 observer;
  bool hasObserver=false;
  struct IceSlab {
    std::unique_ptr<CollisionWorld::CollisionBody> body;
    float waterY = 0.f;
    };
  // Frozen cells that get no slab: dry ones and those under something solid.
  // Kept until landscapeStaticEpoch changes, so they cost no rays every frame.
  struct NoSlab {
    float groundY = 0.f;
    float waterY  = 0.f;
    bool  dry     = false;
    uint64_t moves = 0; // CollisionWorld::landscapeMoves it already knows
    };
  std::unordered_map<uint64_t, NoSlab>    noSlab;
  uint64_t                                noSlabEpoch = 0;
  std::vector<uint64_t>                   desired; // sorted keys, kept for its memory
  JPH::ShapeRefC                          slabShape;
  std::unordered_map<uint64_t, IceSlab>   iceSlabs;
  // Where a slab was: what slept on it wakes once the observer is near and there is still no slab. One is taken away not
  // only by melting: the observer left, the terrain is not loaded, a game is loaded. Then it may come back.
  std::unordered_map<uint64_t, Tempest::Vec3> iceLoads;
  std::vector<BodyData*>                  activeProps;
  uint32_t                                activeIterDepth = 0u;
  bool                                    activeDirty = false;
  uint64_t                                visitStamp = 0u;
  uint32_t                                lastInspectedProps = 0u;
  uint32_t                                burningProps = 0u;
  uint32_t                                frozenProps  = 0u;
  uint32_t                                burnedBreaks = 0u;
  uint32_t                                frostBreaks  = 0u;
  uint64_t                                lastTickUs   = 0u;
  };

struct DynamicWorld::MovableVobs::SlotIterGuard final {
  std::vector<BodyData*>& vec;
  uint32_t& depth;
  bool& dirty;
  uint32_t BodyData::* slotMember;

  static void compactSlotVector(std::vector<BodyData*>& vec,
                                uint32_t BodyData::* slotMember,
                                bool& dirty) noexcept {
    size_t out = 0;
    for(size_t i = 0; i < vec.size(); ++i) {
      auto* elem = vec[i];
      if(elem != nullptr) {
        elem->*slotMember = uint32_t(out);
        vec[out++] = elem;
        }
      }
    vec.resize(out);
    dirty = false;
    }

  static void insertSlot(std::vector<BodyData*>& vec,
                         BodyData& obj,
                         uint32_t BodyData::* slotMember) {
    if(obj.*slotMember != BodyData::InvalidSlot)
      return;
    obj.*slotMember = uint32_t(vec.size());
    vec.push_back(&obj);
    }

  static void eraseSlot(std::vector<BodyData*>& vec,
                        BodyData& obj,
                        uint32_t BodyData::* slotMember,
                        uint32_t iterDepth,
                        bool& dirty) noexcept {
    const uint32_t slot = obj.*slotMember;
    if(slot == BodyData::InvalidSlot)
      return;
    assert(size_t(slot) < vec.size() && vec[slot] == &obj);
    if(iterDepth > 0u) {
      vec[slot] = nullptr;
      obj.*slotMember = BodyData::InvalidSlot;
      dirty = true;
      return;
      }
    const uint32_t lastIdx = uint32_t(vec.size() - 1u);
    if(slot != lastIdx) {
      auto* back = vec[lastIdx];
      vec[slot] = back;
      back->*slotMember = slot;
      }
    vec.pop_back();
    obj.*slotMember = BodyData::InvalidSlot;
    }

  SlotIterGuard(std::vector<BodyData*>& vec, uint32_t& depth, bool& dirty,
                uint32_t BodyData::* slotMember) noexcept
    : vec(vec), depth(depth), dirty(dirty), slotMember(slotMember) {
    ++depth;
    }

  ~SlotIterGuard() noexcept {
    if(--depth == 0u && dirty)
      compactSlotVector(vec, slotMember, dirty);
    }

  SlotIterGuard(const SlotIterGuard&) = delete;
  SlotIterGuard& operator=(const SlotIterGuard&) = delete;
  };

inline void DynamicWorld::MovableVobs::addBody(BodyData& obj) {
  SlotIterGuard::insertSlot(bodies, obj, &BodyData::bodySlot);
  }

inline void DynamicWorld::MovableVobs::removeBody(BodyData& obj) noexcept {
  SlotIterGuard::eraseSlot(bodies, obj, &BodyData::bodySlot, bodiesIterDepth, bodiesDirty);
  }

inline void DynamicWorld::MovableVobs::track(BodyData& obj) {
  if(obj.isTracked())
    return;
  if(obj.streamed)
    obj.streamed->refreshBounds = true;
  SlotIterGuard::insertSlot(tracked, obj, &BodyData::trackedSlot);
  }

inline void DynamicWorld::MovableVobs::untrack(BodyData& obj) noexcept {
  SlotIterGuard::eraseSlot(tracked, obj, &BodyData::trackedSlot, trackedIterDepth, trackedDirty);
  }

inline void DynamicWorld::MovableVobs::insertRider(BodyData& obj) {
  SlotIterGuard::insertSlot(riders, obj, &BodyData::riderSlot);
  }

inline void DynamicWorld::MovableVobs::eraseRider(BodyData& obj) noexcept {
  SlotIterGuard::eraseSlot(riders, obj, &BodyData::riderSlot, ridersIterDepth, ridersDirty);
  }

inline void DynamicWorld::MovableVobs::insertLoose(BodyData& obj) {
  SlotIterGuard::insertSlot(loose, obj, &BodyData::looseSlot);
  }

inline void DynamicWorld::MovableVobs::eraseLoose(BodyData& obj) noexcept {
  SlotIterGuard::eraseSlot(loose, obj, &BodyData::looseSlot, looseIterDepth, looseDirty);
  }

inline DynamicWorld::ElementalState::~ElementalState() {
  for(auto* obj : activeProps) {
    if(obj != nullptr) {
      obj->elementalOwner = nullptr;
      obj->elementalSlot = DynamicWorldTypes::BodyData::InvalidSlot;
      }
    }
  }

inline void DynamicWorld::ElementalState::activateProp(BodyData& obj) {
  if(obj.elementalOwner == this && obj.elementalSlot != DynamicWorldTypes::BodyData::InvalidSlot)
    return;
  if(obj.elementalOwner != nullptr && obj.elementalOwner != this)
    obj.elementalOwner->eraseProp(obj);
  obj.elementalOwner = this;
  MovableVobs::SlotIterGuard::insertSlot(activeProps, obj, &BodyData::elementalSlot);
  }

inline void DynamicWorld::ElementalState::eraseProp(BodyData& obj) noexcept {
  if(obj.elementalOwner != this || obj.elementalSlot == DynamicWorldTypes::BodyData::InvalidSlot)
    return;
  MovableVobs::SlotIterGuard::eraseSlot(activeProps, obj, &BodyData::elementalSlot, activeIterDepth, activeDirty);
  obj.elementalOwner = nullptr;
  }

inline void DynamicWorld::ElementalState::clearActiveProps() noexcept {
  for(size_t i = 0; i < activeProps.size(); ++i) {
    if(auto* obj = activeProps[i]; obj != nullptr) {
      obj->elementalOwner = nullptr;
      obj->elementalSlot = DynamicWorldTypes::BodyData::InvalidSlot;
      activeProps[i] = nullptr;
      }
    }
  if(activeIterDepth > 0u)
    activeDirty = true;
  else {
    activeProps.clear();
    activeDirty = false;
    }
  }

inline DynamicWorldTypes::BodyData::~BodyData() {
  if(elementalOwner != nullptr)
    elementalOwner->eraseProp(*this);
  if(registry != nullptr) {
    (platform ? registry->platforms : registry->entities).erase(key);
    registry->eraseRider(*this);
    registry->eraseLoose(*this);
    }
  if(movableOwner != nullptr) {
    movableOwner->untrack(*this);
    movableOwner->removeBody(*this);
    }
  }

struct DynamicWorldTypes::NpcBody {
  NpcBody(float radius, float height, bool logical):radius(radius),cylinderHeight(height),suspended(logical),logical(logical) {
    if(!logical)
      createShape();
    }

  void createShape() {
    if(radius>0.f) {
      if(cylinderHeight>0.f)
        shape = new JPH::CapsuleShape(CollisionWorld::toMeters(cylinderHeight*0.5f), CollisionWorld::toMeters(radius));
      else
        shape = new JPH::SphereShape(CollisionWorld::toMeters(radius));
      }
    }

  JPH::ShapeRefC shape;
  std::unique_ptr<CollisionWorld::VirtualCharacter> virtualCharacter;
  CollisionWorld::FloorHitCache floorHitCache;
  bool virtualDiagnosticsEnabled = false;
  std::unique_ptr<CharacterVirtualDiagnostics::NpcMove> virtualDiagnosticMove;
  void*         userPointer = nullptr;
  float         radius      = 0.f;
  float         cylinderHeight = 0.f;
  Tempest::Vec3 pos      = {};
  const NpcWalkCursor* walk = nullptr;
  uint64_t walkPhysicsFrame = 0; // Last placement already seen by the active/frozen pass.
  Tempest::Vec3 queryPosition() const { return walk ? walk->read().position : pos; }
  float queryAngle() const { return walk ? float(walk->read().degrees*M_PI)/180.f-float(M_PI_2) : angle; }
  bool walkRayPose(const Tempest::Vec3& start,const Tempest::Vec3& end,float extR,Tempest::Vec3& at,float& yaw) const {
    at=pos;
    yaw=angle;
    if(!walk)
      return true;
    // Includes the offset centre, the doubled hit ellipsoid, and the looser
    // segment-to-bone candidate test. Reject the swept box before replay.
    const float pad=4*maxR+2*extR+1.f;
    const auto outside=[pad](float a,float b,float lo,float hi) {
      return std::max(a,b)+pad<lo || std::min(a,b)-pad>hi;
      };
    if(outside(start.x,end.x,walk->lo.x,walk->hi.x) || outside(start.z,end.z,walk->lo.z,walk->hi.z) ||
       outside(start.y,end.y,walk->lo.y,walk->hi.y))
      return false;
    const auto pose=walk->read();
    at=pose.position;
    yaw=float(pose.degrees*M_PI)/180.f-float(M_PI_2);
    return true;
    }
  float         h        = 0;
  float         gPadd    = 0.f;
  float         stepSz   = 0.f;
  bool          enable   = true;
  bool          suspended = false;
  bool          logical   = false;
  size_t        frozen   = size_t(-1);
  size_t        activeSlot = size_t(-1);
  uint64_t      lastMove = 0;

  // Relevant for npc-to-npc collision; Jolt does not move these ellipsoids.
  float         angle    = 0;
  Tempest::Vec3 bboxCen  = {};
  Tempest::Vec3 bboxSize = {};
  float         maxRXZ   = 0;
  float         maxRY    = 0;

  float         maxR     = 0;

  Tempest::Vec3 offsetCenter(float c, float s) const {
    auto off = bboxCen;
    return Tempest::Vec3(off.x*c - off.z*s,
                         off.y,
                         off.x*s + off.z*c);
    }

  float ellipsoidRadius(Tempest::Vec3 dir, float c, float s) const {
    s = -s; // need to cancel object rotation

    Tempest::Vec3 radius = bboxSize;
    dir = Tempest::Vec3(dir.x*c - dir.z*s,
                        dir.y,
                        dir.x*s + dir.z*c);
    return (dir * radius).length();
    }

  Npc* toNpc() const {
    return reinterpret_cast<Npc*>(userPointer);
    }

  auto groundOffset() const {
    const float extPadding = 15.f; // Khorinis port hack
    return h*0.5f + gPadd*0.5f + extPadding;
    }

  auto centerPosition() const {
    float padd = groundOffset();
    const auto& at = queryPosition();
    return Tempest::Vec3(at.x, at.y+padd, at.z);
    }

  void setPosition(const Tempest::Vec3& p) {
    pos = p;
    }
  };

struct DynamicWorld::NpcBodyList final {
  struct Record final {
    NpcBody* body = nullptr;
    };

  NpcBodyList(DynamicWorld& wrld, bool indexActive):wrld(wrld){
    if(indexActive)
      cells=std::make_unique<NpcContactGrid>();
    body  .reserve(1024);
    frozen.reserve(1024);
    }

  NpcBody* create(const Tempest::Vec3 &min, const Tempest::Vec3 &max, bool logical) {
    auto  size    = max - min;
    float radius  = std::min(size.y*0.5f, std::min(size.x, size.z))*0.5f; // npc-to-landscape collision size
    float height  = size.y;

    // ghostPadding = 90;
    float ghostPadding = height*0.5f;
    float cHeight      = std::max(height-2.f*radius-ghostPadding, 0.f);

    // The custom movement controller queries this capsule without registering a simulated body.
    NpcBody* obj = new NpcBody(radius, cHeight, logical);

    obj->h      = height;
    obj->gPadd  = ghostPadding;

    obj->bboxCen  = (max+min)*0.5f;
    obj->bboxSize = (max-min)*0.5f;

    // safe tunneling size
    obj->stepSz   = radius;
    obj->stepSz   = std::min(obj->stepSz, std::abs(max.x));
    obj->stepSz   = std::min(obj->stepSz, std::abs(min.x));
    obj->stepSz   = std::min(obj->stepSz, std::abs(max.z));
    obj->stepSz   = std::min(obj->stepSz, std::abs(min.z));

    // searchable radius, where we use logica-position(obj->pos), instead of physical center
    obj->maxRXZ   = std::max(obj->maxRXZ, std::abs(max.x));
    obj->maxRXZ   = std::max(obj->maxRXZ, std::abs(min.x));
    obj->maxRXZ   = std::max(obj->maxRXZ, std::abs(max.z));
    obj->maxRXZ   = std::max(obj->maxRXZ, std::abs(min.z));
    obj->maxRY    = std::max(obj->maxRY,  std::abs(max.y));
    obj->maxRY    = std::max(obj->maxRY,  std::abs(min.y));

    maxRXZ = std::max(maxRXZ, obj->maxRXZ);
    maxRY  = std::max(maxRY,  obj->maxRY);

    obj->maxR = std::max(obj->maxRXZ, obj->maxRY);

    if(!logical)
      add(obj);
    return obj;
    }

  void add(NpcBody* b){
    b->activeSlot=body.size();
    if(cells)
      cells->add(b->pos.x,b->pos.z);
    body.push_back(Record{b});
    }

  void addFrozen(NpcBody* b) {
    b->frozen=frozen.size();
    frozenCells.add(b->pos.x,b->pos.z);
    frozen.push_back(Record{b});
    }

  // Place in the active list followed by the frozen one.
  size_t order(const NpcBody& b) const { return b.frozen==size_t(-1) ? b.activeSlot : body.size()+b.frozen; }

  void removeActive(size_t i) {
    if(cells)
      cells->eraseSwap(i);
    body.back().body->activeSlot=i;
    body[i].body->activeSlot=size_t(-1);
    body[i]=body.back();
    body.pop_back();
    }

  void removeFrozen(size_t i) {
    frozenCells.eraseSwap(i);
    frozen.back().body->frozen=i;
    frozen[i].body->frozen=size_t(-1);
    frozen[i]=frozen.back();
    frozen.pop_back();
    }

  bool del(NpcBody* b) {
    if(b==nullptr)
      return false;
    if(b->activeSlot<body.size() && body[b->activeSlot].body==b) {
      removeActive(b->activeSlot);
      return true;
      }
    if(b->frozen<frozen.size() && frozen[b->frozen].body==b) {
      removeFrozen(b->frozen);
      return true;
      }
    // Defensive linear fallback if cached slot indices are ever stale.
    for(size_t i=0;i<body.size();++i) {
      if(body[i].body==b) {
        removeActive(i);
        return true;
        }
      }
    for(size_t i=0;i<frozen.size();++i) {
      if(frozen[i].body==b) {
        removeFrozen(i);
        return true;
        }
      }
    return false;
    }

  void syncFrozenCell(NpcBody& n) {
    if(n.frozen==size_t(-1))
      return;
    frozenCells.move(n.frozen,n.pos.x,n.pos.z);
    }

  void onMove(NpcBody& n){
    if(n.frozen==size_t(-1)) {
      n.lastMove = tick;
      return;
      }

    // A teleported body or a step across a 512 cm cell boundary promotes the
    // body back to active. Steps within the same cell keep their frozen slot.
    if(frozenCells.sameCell(n.frozen,n.pos.x,n.pos.z))
      return;

    removeFrozen(n.frozen);
    add(&n);
    n.lastMove = tick;
    }

  float raySphereTest(const Tempest::Vec3& origin, const Tempest::Vec3& dir, const Tempest::Vec3& sphere, float R) const {
    auto oc = origin - sphere;

    // Quadratic coefficients for (ray.origin + t*ray.direction - center)^2 = radius^2
    float a = 1.f; // Always 1 if direction is normalized
    float b = 2.0f * Tempest::Vec3::dotProduct(oc, dir);
    float c = Tempest::Vec3::dotProduct(oc,oc) - R*R;

    float discriminant = b * b - 4 * a * c;
    if(discriminant < 0)
      return -1;
    // Find the nearest intersection point (smallest positive t)
    float t0 = (-b - std::sqrt(discriminant)) / (2.0f * a);
    float t1 = (-b + std::sqrt(discriminant)) / (2.0f * a);

    if(t0 > 0)
      return t0;
    if(t1 > 0)
      return t1;
    return -1; // Intersection is behind the ray
    }

  float rayEllipseTest(const Tempest::Vec3& origin, const Tempest::Vec3& dir, const Tempest::Vec3& cen, const Tempest::Vec3& size) const {
    if(size.x<=0.001f || size.y<=0.001f || size.z<=0.001f)
      return -1.f;

    auto  ori = origin - cen;
    auto  oc  = Tempest::Vec3(ori.x/size.x, ori.y/size.y, ori.z/size.z);
    auto  dx  = Tempest::Vec3(dir.x/size.x, dir.y/size.y, dir.z/size.z);
    auto  ndx = Tempest::Vec3::normalize(dx);

    float t   = raySphereTest(oc, ndx, Tempest::Vec3(0.f), 1.f);
    if(t<=0)
      return t;

    auto hit = (ndx*t);
    hit.x *= size.x;
    hit.y *= size.y;
    hit.z *= size.z;

    return hit.length();
    }

  static constexpr float HitBoxScale = 2; // to address overly small bboxes

  // One step of a flight against the same ellipsoid as rayTest. The ellipsoid reaches through a thin wall, so
  // clear(from,to) has to agree that nothing solid stands between the flight and the body. It is asked where the
  // flight enters the ellipsoid, where it passes the body and where it leaves: places of the flight, not of the
  // step, so the steps do not change who is hit. ends: a wall is at the end of the step.
  template<class F>
  bool flightTest(NpcBody& npc, const Tempest::Vec3& s, const Tempest::Vec3& dir, float tMax, float extR, bool ends,
                  F& clear, float& proj) {
    if(!npc.enable || npc.toNpc()==nullptr)
      return false;

    Tempest::Vec3 at;
    float yaw;
    if(!npc.walkRayPose(s,s+dir*tMax,extR,at,yaw))
      return false;
    if((at-s-dir*Tempest::Vec3::dotProduct(at-s,dir)).length()>npc.maxR+extR) // the sphere of rayTest
      return false;

    const auto mid  = at + npc.offsetCenter(std::cos(yaw), std::sin(yaw));
    const auto size = npc.bboxSize*HitBoxScale+extR;
    if(size.x<=0.001f || size.y<=0.001f || size.z<=0.001f)
      return false;
    const Tempest::Vec3 o((s.x-mid.x)/size.x, (s.y-mid.y)/size.y, (s.z-mid.z)/size.z);
    const Tempest::Vec3 d(dir.x/size.x, dir.y/size.y, dir.z/size.z);
    const float a = Tempest::Vec3::dotProduct(d,d), b = Tempest::Vec3::dotProduct(o,d);
    const float q = b*b - a*(Tempest::Vec3::dotProduct(o,o)-1.f);
    if(q<0.f)
      return false;
    const float in   = (-b-std::sqrt(q))/a, out = (-b+std::sqrt(q))/a;
    const float pass = std::clamp(Tempest::Vec3::dotProduct(mid-s,dir),in,out);
    // Not from the wall itself: a ray that starts on its face may miss it.
    const float last = ends ? std::max(tMax-1.f,0.f) : tMax;
    for(const float t:{in,pass,out}) {
      if(t<-0.1f || t>=tMax)  // two steps must not both round a place between them away
        continue;
      proj = std::clamp(t,0.f,last);
      const auto from = s+dir*proj;
      if(clear(from,Tempest::Vec3(mid.x, std::clamp(from.y,mid.y-npc.bboxSize.y,mid.y+npc.bboxSize.y), mid.z)))
        return true;
      }
    return false;
    }

  bool rayTest(NpcBody& npc, const Tempest::Vec3& s, const Tempest::Vec3& dir, float tMax, float extR, float& proj) {
    if(!npc.enable)
      return false;

    Tempest::Vec3 at;
    float yaw;
    if(!npc.walkRayPose(s,s+dir*tMax,extR,at,yaw) || raySphereTest(s, dir, at, npc.maxR+extR)<0.f)
      return false;

    const float acos = std::cos(yaw), asin = std::sin(yaw);
    const auto  pos  = at + npc.offsetCenter(acos, asin);

    const float t = rayEllipseTest(s, dir, pos, npc.bboxSize*HitBoxScale+extR);
    if(t<0.f || t>=tMax)
      return false;
    proj = t;
    return true;
    }

  // How far a walker's interval lets its pose go from pos, the point the indexes know.
  void noteWalk(const NpcBody& n) {
    if(!n.walk)
      return;
    maxWalkXZ = std::max({maxWalkXZ, n.pos.x-n.walk->lo.x, n.walk->hi.x-n.pos.x,
                                     n.pos.z-n.walk->lo.z, n.walk->hi.z-n.pos.z});
    }

  // Every body a segment could meet in rayTest or nearTest, and some more: the active ones in the order of
  // body, then the frozen ones in theirs. visit must not query or change the list.
  template<class F>
  void visitRay(const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, F visit) {
    // Off pos in the plane: the box's middle by up to sqrt(2)*maxRXZ, then the doubled ellipsoid of rayTest or
    // the 2*maxR of nearTest. 8 cm cover the rounding of long rays.
    const float  pad      = 1.5f*maxRXZ + 2.f*std::max(maxRXZ,maxRY) + extR + maxWalkXZ + 8.f;
    const size_t estCells = NpcContactGrid::estimateSegmentCells(s.x,s.z,e.x,e.z,pad);

    if(!body.empty()) {
      if(cells && estCells<body.size()) {
        cells->candidatesSegment(s.x,s.z,e.x,e.z,pad,querySlots);
        for(auto slot:querySlots)
          visit(*body[slot].body);
        } else {
        for(auto& i:body)
          visit(*i.body);
        }
      }

    if(!frozen.empty()) {
      if(estCells<frozen.size()) {
        frozenCells.candidatesSegment(s.x,s.z,e.x,e.z,pad,querySlots);
        for(auto slot:querySlots)
          visit(*frozen[slot].body);
        } else {
        for(auto& i:frozen)
          visit(*i.body);
        }
      }
    }

  // Somebody in the square of a level surface who is deeper in it than a step and whose head is above it.
  bool throughSurface(const Tempest::Vec3& at, float half, float step) {
    bool ret = false;
    visitRay(at,at-Tempest::Vec3(0,1,0),half,[&](const NpcBody& npc) {
      const auto  pos = npc.queryPosition();
      const float dx  = std::max(std::abs(pos.x-at.x)-half,0.f);
      const float dz  = std::max(std::abs(pos.z-at.z)-half,0.f);
      if(npc.enable && dx*dx+dz*dz<npc.maxRXZ*npc.maxRXZ && pos.y<at.y-step &&
         pos.y+npc.bboxCen.y+npc.bboxSize.y>at.y)
        ret = true;
      });
    return ret;
    }

  // The frozen bodies in the XZ box and its cell neighborhood, in the order of frozen.
  template<class F>
  void visitFrozen(float loX, float hiX, float loZ, float hiZ, F&& visit) const {
    if(frozen.empty() || !std::isfinite(loX) || !std::isfinite(hiX) || !std::isfinite(loZ) || !std::isfinite(hiZ) ||
       static_cast<double>(hiX)+2.0<static_cast<double>(loX) ||
       static_cast<double>(hiZ)+2.0<static_cast<double>(loZ))
      return;
    const double cs     = static_cast<double>(NpcContactGrid::CellSize);
    const double cellsX = (static_cast<double>(hiX)-static_cast<double>(loX))/cs+2.0;
    const double cellsZ = (static_cast<double>(hiZ)-static_cast<double>(loZ))/cs+2.0;
    int x0 = 0, x1 = 0, z0 = 0, z1 = 0;
    if(NpcContactGrid::tryCellBounds(static_cast<double>(loX)-1.0,static_cast<double>(hiX)+1.0,
                                     static_cast<double>(loZ)-1.0,static_cast<double>(hiZ)+1.0,
                                     x0,x1,z0,z1) &&
       cellsX*cellsZ<static_cast<double>(frozen.size())) {
      frozenCells.candidatesBox(loX,hiX,loZ,hiZ,querySlots);
      for(auto slot:querySlots)
        visit(*frozen[slot].body);
      } else {
      for(const auto& r:frozen)
        visit(*r.body);
      }
    }

  NpcBody* rayTest(const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, const Npc* except, float* distance = nullptr) {
    NpcBody* ret     = nullptr;
    auto     dir     = Tempest::Vec3::normalize(e-s);
    auto     tMax    = (e-s).length();
    float    tHit    = tMax;

    visitRay(s,e,extR,[&](NpcBody& npc) {
      float proj = 0;
      if(npc.toNpc()!=except && rayTest(npc, s, dir, tMax, extR, proj) && proj<tHit) {
        ret  = &npc;
        tHit = proj;
        }
      });
    if(distance!=nullptr)
      *distance=tHit;
    return ret;
    }

  // The first body one step of a flight meets (flightTest). clear may ask the static world, not the list.
  template<class F>
  NpcBody* firstOnFlight(const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, const Npc* except, bool ends, F clear,
                         float& distance) {
    NpcBody*    ret  = nullptr;
    const float tMax = (e-s).length();
    if(tMax<=0.f)
      return nullptr;
    const auto  dir  = (e-s)/tMax;
    visitRay(s,e,extR,[&](NpcBody& npc) {
      float proj = 0;
      if(npc.toNpc()!=except && flightTest(npc,s,dir,tMax,extR,ends,clear,proj) && (ret==nullptr || proj<distance)) {
        ret      = &npc;
        distance = proj;
        }
      });
    return ret;
    }

  // the segment passes near the npc: within twice its box's reach of the box's middle (its bones may
  // stick out of the box: a head over a short collision box); proj: how far along
  bool nearTest(NpcBody& npc, const Tempest::Vec3& s, const Tempest::Vec3& dir, float tMax, float extR, float& proj) {
    if(!npc.enable)
      return false;
    Tempest::Vec3 at;
    float yaw;
    if(!npc.walkRayPose(s,s+dir*tMax,extR,at,yaw))
      return false;
    const float acos = std::cos(yaw), asin = std::sin(yaw);
    const auto  cen  = at + npc.offsetCenter(acos, asin);
    const float r    = 2.f*npc.maxR + extR;
    const float t    = std::clamp(Tempest::Vec3::dotProduct(cen-s,dir), 0.f, tMax);
    if((s+dir*t-cen).quadLength()>r*r)
      return false;
    proj = t;
    return true;
    }

  // The npcs whose body the segment meets, the one met first ahead, until take(npc,distance) keeps one. meets(npc,
  // distance) looks at the bones of every npc near the segment: a stretched arm may be in the way before the body of
  // an npc whose middle is nearer.
  template<class M, class F>
  bool rayTestAll(const Tempest::Vec3& s, const Tempest::Vec3& e, float extR, M meets, F take) {
    auto  dir  = Tempest::Vec3::normalize(e-s);
    auto  tMax = (e-s).length();
    // Both may ask for another ray: it finds the buffer taken and fills its own.
    auto  hits = std::move(rayHits);
    hits.clear();
    visitRay(s,e,extR,[&](NpcBody& npc) {
      float proj = 0;
      if(nearTest(npc, s, dir, tMax, extR, proj))
        hits.push_back({tMax,proj,&npc});
      });
    size_t met = 0;
    for(auto h:hits)
      if(meets(*h.npc->toNpc(),h.distance))
        hits[met++] = h;
    hits.resize(met);
    std::sort(hits.begin(),hits.end(),[](const RayHit& a, const RayHit& b) {
      return a.distance!=b.distance ? a.distance<b.distance : a.middle<b.middle;
      });
    bool taken = false;
    for(size_t i=0;i<hits.size() && !taken;++i)
      taken = take(*hits[i].npc->toNpc(),hits[i].distance);
    rayHits = std::move(hits);
    return taken;
    }

  bool hasCollision(const DynamicWorld::NpcItem& obj, Tempest::Vec3& normal, Npc*& npc, float& colDepth) {
    static bool disable=false;
    if(disable)
      return false;

    const NpcBody* pn = obj.obj;
    if(pn==nullptr)
      return false;

    const NpcBody& n = *pn;
    bool ret = false;
    // n itself may be in either list, or alone there with a neighbour: the pair test tells them apart.
    const auto test = [&](const NpcBody& other) {
      if(replaySeq!=0 && hiddenByReplay(other))
        return;
      if(other.enable && hasCollision(n,other,normal,colDepth)) {
        npc = other.toNpc();
        ret = true;
        }
      };
    const float reach = maxRXZ + n.maxRXZ;
    visitFrozen(n.pos.x-reach,n.pos.x+reach,n.pos.z-reach,n.pos.z+reach,test);
    if(ret)
      return true;
    if(cells) {
      cells->candidates(n.pos.x,n.pos.z,reach,querySlots);
      for(auto i:querySlots)
        test(*body[i].body);
      } else {
      for(auto& i:body)
        test(*i.body);
      }
    return ret;
    }

  bool hasCollision(const NpcBody& a, const NpcBody& b, Tempest::Vec3& normal, float& colDepth) const;
  bool hiddenByReplay(const NpcBody& b) const;

  void tickAabbs() {
    for(size_t i=0;i<body.size();) {
      auto& npc=*body[i].body;
      if(npc.walk && npc.walkPhysicsFrame!=npc.walk->visibleFrame()) {
        npc.walkPhysicsFrame=npc.walk->visibleFrame();
        npc.lastMove=tick;
        }
      if(npc.lastMove!=tick) {
        removeActive(i);
        addFrozen(&npc);
        } else {
        ++i;
        }
      }
    ++tick;
    }

  struct ClipObstacle final {
    NpcBody* body  = nullptr;
    float    depth = 0.f;
    };

  DynamicWorld&         wrld;
  std::vector<Record>   body, frozen;
  std::unique_ptr<NpcContactGrid> cells;
  NpcContactGrid        frozenCells;
  mutable std::vector<size_t> querySlots;
  std::vector<ClipObstacle>   clipObstacles;
  std::vector<std::pair<size_t,Npc*>> riders; // of moving supports, with their order
  struct RayHit { float distance, middle; NpcBody* npc; }; // along the ray: to its bones, to its middle
  std::vector<RayHit>          rayHits;

  uint64_t              tick   = 0;
  float                 maxRXZ = 0;
  float                 maxWalkXZ = 0;
  uint32_t              replaySeq = 0;
  float                 maxRY  = 0;
  };

struct DynamicWorld::BulletsList final {
  BulletsList(DynamicWorld& wrld):wrld(wrld){
    }

  BulletBody* add(BulletCallback* cb) {
    BulletBody b(&wrld,cb);
    body.push_front(std::move(b));
    return &body.front();
    }

  void del(BulletBody* b) {
    for(auto i=body.begin(), e=body.end();i!=e;++i){
      if(&(*i)==b) {
        if(wrld.bulletTrace!=nullptr)
          wrld.bulletTrace->forget(*i);
        body.erase(i);
        return;
        }
      }
    }

  void tick(uint64_t dt) {
    for(auto& i:body) {
      if(i.worldStopped) continue;
      wrld.moveBullet(i,i.dir,dt);
      if(i.cb!=nullptr)
        i.cb->onMove();
      }
    }

  // An npc has moved from `from` to where it stands, the projectiles hung in the air meanwhile. For the npc each of them
  // came by the same way backwards: only that way is tested here, the flights are in moveBullet.
  void onMoveNpc(NpcBody& npc, NpcBodyList& list, const Tempest::Vec3& from) {
    if(body.empty() || npc.toNpc()==nullptr)
      return;
    const auto  way = npc.pos-from;
    const float len = way.length();
    if(len<=0.f)
      return;
    for(auto& i:body) {
      if(i.cb==nullptr || i.worldStopped)
        continue;
      const bool precise = i.cb->isPrecise();
      // The ellipsoid of the npc reaches through a thin wall, the bones do not.
      const auto clear   = [&](const Tempest::Vec3&, const Tempest::Vec3& mid) {
        return !wrld.bulletObstacle(i.isSpell(),i.pos,mid).hasHit;
        };
      float proj = 0;
      if(precise ? list.nearTest(npc,i.pos+way,way/-len,len,i.tgRange,proj)
                 : npc.toNpc()!=i.cb->origin() && list.flightTest(npc,i.pos+way,way/-len,len,i.tgRange,false,clear,proj)) {
        if(wrld.bulletTrace!=nullptr)
          wrld.bulletTrace->write(i,i.cb,"moving_npc",0,npc.toNpc());
        // The bones follow after the move: they are still where the npc came from.
        const bool hit = precise ? i.cb->onCollidePrecise(*npc.toNpc(),i.pos,i.pos-way) : i.cb->onCollide(*npc.toNpc());
        if(wrld.bulletTrace!=nullptr)
          wrld.bulletTrace->write(i,i.cb,hit ? "moving_npc_hit" : "moving_npc_pass",0,npc.toNpc());
        if(hit)
          i.cb->onStop();
        }
      }
    }

  std::list<BulletBody> body;
  DynamicWorld&         wrld;
  };

struct DynamicWorld::BBoxList final {
  BBoxList(DynamicWorld& wrld):wrld(wrld){
    }

  void add(BBoxBody* b) {
    body.emplace_back(b);
    }

  void del(BBoxBody* b) {
    for(auto i=body.begin(), e=body.end();i!=e;++i){
      if(*i==b) {
        body.erase(i);
        return;
        }
      }
    }

  BBoxBody* rayTest(const Tempest::Vec3& from, const Tempest::Vec3& to) {
    for(auto* i:body) {
      const auto& obj = *i->shape->body;
      const JPH::RayCast ray(CollisionWorld::toMeters(from-obj.position()), CollisionWorld::toMeters(to-from));
      JPH::RayCastSettings settings;
      settings.mTreatConvexAsSolid = false;
      JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> hits;
      obj.shape()->CastRay(ray,settings,JPH::SubShapeIDCreator(),hits);
      if(hits.HadHit())
        return i;
      }
    return nullptr;
    }

  std::vector<BBoxBody*> body;
  DynamicWorld&          wrld;
  };

struct DynamicWorld::ItemHulls {
  std::unordered_map<std::string,ItemHull> shapes;
  };
