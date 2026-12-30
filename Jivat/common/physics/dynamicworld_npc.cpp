#include "dynamicworld_internal.h"

#include "utils/dbgpainter.h"

namespace {
bool isNpcMoveSkipped(const Tempest::Vec3& displacement) {
  constexpr float eps = 2.f; // Legacy component-wise two centimetre skip.
  return std::abs(displacement.x)<eps && std::abs(displacement.y)<eps && std::abs(displacement.z)<eps;
  }

int computeMoveSubdivisions(const Tempest::Vec3& dp, float stepSz, float height) {
  static constexpr int kMaxSubdivisions = 256;
  const double dx    = double(dp.x);
  const double dy    = double(dp.y);
  const double dz    = double(dp.z);
  const double xzSq  = dx * dx + dz * dz;
  const double r     = double(stepSz);
  const double halfH = double(height) * 0.5;
  int count = 1;
  if((r > 0.0 && xzSq > r * r) || (halfH > 0.0 && dy > halfH)) {
    const double rawXZ = r > 0.0 ? std::ceil(std::sqrt(xzSq) / r) : 1.0;
    const double rawY  = halfH > 0.0 ? std::ceil(std::abs(dy) / halfH) : 1.0;
    const int countXZ  = int(std::clamp(rawXZ, 1.0, double(kMaxSubdivisions)));
    const int countY   = int(std::clamp(rawY,  1.0, double(kMaxSubdivisions)));
    count = std::max(countXZ, countY);
    }
  return count;
  }
}

DynamicWorldTypes::NpcItem::~NpcItem() {
  if(owner==nullptr || obj==nullptr)
    return;
  if(!obj->suspended)
    owner->npcList->del(obj);
  delete obj;
  }

bool DynamicWorld::NpcItem::hasBody() const {
  return obj!=nullptr && !obj->suspended;
  }

bool DynamicWorld::NpcItem::bodySuspended() const {
  return obj!=nullptr && obj->suspended;
  }

bool DynamicWorld::NpcItem::isLogical() const {
  return obj!=nullptr && obj->logical;
  }

bool DynamicWorld::NpcItem::collisionRequested() const {
  return obj!=nullptr && obj->enable;
  }

void DynamicWorld::NpcItem::setLogical(bool logical) {
  if(!obj || obj->logical==logical)
    return;
  obj->logical=logical;
  if(logical)
    suspendBody();
  else
    resumeBody();
  }

void DynamicWorld::NpcItem::suspendBody() {
  if(!hasBody())
    return;
  // Keep the placement and dimensions for read-only queries and ordinary saves.
  owner->npcList->del(obj);
  obj->frozen = size_t(-1);
  obj->floorHitCache = {};
  resetVirtual();
  obj->shape = nullptr;
  obj->suspended = true;
  }

void DynamicWorld::NpcItem::resumeBody(PhysicsDemand::Site site) {
  if(!bodySuspended() || obj->logical)
    return;
  PhysicsDemand::Query query(owner->demand(),"resume-npc",obj->pos,obj->pos,obj->radius,site);
  query.woke(1);
  obj->createShape();
  owner->npcList->add(obj);
  owner->npcList->onMove(*obj);
  obj->suspended = false;
  }

void DynamicWorld::NpcItem::setPosition(const Tempest::Vec3& pos, bool keepSuspended) {
  if(obj) {
    if(obj->logical || (keepSuspended && obj->suspended)) {
      implSetPosition(pos);
      return;
      }
    resumeBody();
    resetVirtual();
    implSetPosition(pos);
    if(obj->walk && obj->walkPhysicsFrame==obj->walk->visibleFrame()) {
      owner->npcList->syncFrozenCell(*obj);
      return; // Materializing an already observed step is not another physical move.
      }
    owner->npcList->onMove(*obj);
    //NOTE: not very usefull, but can create non-trivial cases, for spells
    // owner->bulletList->onMoveNpc(*obj,*owner->npcList);
    }
  }

void DynamicWorld::NpcItem::implSetPosition(const Tempest::Vec3& pos) {
  if(owner->npcList->cells && obj->activeSlot!=size_t(-1))
    owner->npcList->cells->move(obj->activeSlot,pos.x,pos.z);
  obj->setPosition(pos);
  owner->npcList->noteWalk(*obj);
  }

void DynamicWorld::NpcItem::setEnable(bool e) {
  if(obj==nullptr)
    return;
  resumeBody();
  if(obj->enable==e)
    return;
  obj->enable = e;
  if(obj->logical)
    return;
  resetVirtual();
  owner->world->touchAabbs();
  }

bool DynamicWorld::NpcItem::isEnabled() const {
  return hasBody() && obj->enable;
  }

void DynamicWorld::NpcItem::setUserPointer(void *p) {
  obj->userPointer = p;
  }

auto DynamicWorld::NpcItem::center() const -> Tempest::Vec3 {
  return obj!=nullptr ? obj->centerPosition() : Tempest::Vec3();
  }

float DynamicWorld::NpcItem::centerY() const {
  return center().y;
  }

auto DynamicWorld::NpcItem::centerAsym() const -> Tempest::Vec3 {
  const float acos = std::cos(obj->queryAngle()), asin = std::sin(obj->queryAngle());
  return obj->offsetCenter(acos, asin);
  }

float DynamicWorld::NpcItem::groundOffset() const {
  return obj->groundOffset();
  }

float DynamicWorld::NpcItem::radiusXZ() const {
  return obj->maxRXZ;
  }

float DynamicWorld::NpcItem::capsuleRadius() const {
  return obj!=nullptr ? obj->radius : 0.f;
  }

float DynamicWorld::NpcItem::capsuleHeight() const {
  return obj!=nullptr ? obj->cylinderHeight+2.f*obj->radius : 0.f;
  }

Tempest::Vec3 DynamicWorld::NpcItem::position() const {
  return obj->queryPosition();
  }

bool DynamicWorld::NpcItem::canHoldMovingPlacement() const {
  return hasBody() && obj->frozen==size_t(-1) && obj->lastMove==owner->npcList->tick;
  }

bool DynamicWorld::NpcItem::isWalkFrozen() const {
  return hasBody() && obj->frozen!=size_t(-1);
  }

bool DynamicWorld::NpcItem::publishWalkIndex() {
  if(obj->frozen==size_t(-1))
    return false;
  // The frozen cell can update or promote the body into the active list. Later NPCs
  // must see exactly the change onMove would have made in this actor's slot.
  obj->pos=obj->walk->read().position;
  owner->npcList->noteWalk(*obj);
  owner->npcList->onMove(*obj);
  obj->walkPhysicsFrame=obj->walk->visibleFrame();
  return true;
  }

void DynamicWorld::NpcItem::setWalkCursor(const NpcWalkCursor* cursor) {
  obj->walk = cursor;
  if(cursor) {
    obj->walkPhysicsFrame = cursor->start;
    owner->npcList->noteWalk(*obj);
    }
  }

void DynamicWorld::NpcItem::setRotation(float a) {
  obj->angle = float(a*M_PI)/180.f - float(M_PI_2);
  }

void DynamicWorld::NpcItem::setScale(const Tempest::Vec3&) {
  // NOP for now
  }

void DynamicWorld::NpcItem::debugDraw(DbgPainter& p) const {
  const auto extent = Tempest::Vec3(obj->radius, obj->cylinderHeight*0.5f+obj->radius, obj->radius);
  const auto center = obj->centerPosition();
  p.setPen(Tempest::Color(1,0.5f,0));
  p.drawAabb(center-extent,center+extent);
  /*
  auto tr = Tempest::Matrix4x4::mkIdentity();
  tr.translate(obj->pos);
  tr.rotateOY(-float(obj->angle*180.f/M_PI));

  p.setPen(Tempest::Color(1,0,1));
  p.drawObb(tr, obj->bbox);

  auto& a = *obj;
  const float acos = std::cos(a.angle), asin = std::sin(a.angle);
  const auto apos = a.pos + a.offsetCenter(acos, asin);
  p.drawPoint(apos, 10);
  */
  }

bool DynamicWorld::NpcItem::testMove(const Tempest::Vec3& to, CollisionTest& out, bool groupWorldQueries) {
  if(!obj)
    return false;
  return testMove(to,obj->pos,out,groupWorldQueries);
  }

bool DynamicWorld::NpcItem::testMove(const Tempest::Vec3& to, const Tempest::Vec3& pos0, CollisionTest& out, bool groupWorldQueries) {
  if(!obj || obj->logical)
    return false;
  resumeBody();
  auto prev = obj->pos;
  auto code = implTryMove(to,pos0,out,groupWorldQueries);
  obj->setPosition(prev);
  return code==MoveCode::MC_OK;
  }

bool DynamicWorld::NpcItem::testSideMove(const Tempest::Vec3& to, int& blockedStep) {
  if(!obj || obj->logical)
    return false;
  resumeBody();
  const auto start = obj->pos;
  CollisionTest trial;
  const auto code = implTryMove(to,start,trial,true,&blockedStep,true);
  obj->setPosition(start);
  return code==MoveCode::MC_OK;
  }

void DynamicWorld::NpcItem::prefetchMove(const Tempest::Vec3& to, MoveWorldPrefetch& out) const {
  out.valid = false;
  if(!hasBody() || obj->shape==nullptr)
    return;
  const auto initial = obj->pos;
  const auto dp = to - initial;
  if(!std::isfinite(dp.x) || !std::isfinite(dp.y) || !std::isfinite(dp.z))
    return;
  if(isNpcMoveSkipped(dp))
    return;
  const int count = computeMoveSubdivisions(dp, obj->stepSz, obj->h);
  const float padd = obj->groundOffset();
  const auto centerAt = [&](int i) {
    const auto p = initial + dp*(float(i)/float(count));
    return Tempest::Vec3(p.x,p.y+padd,p.z);
    };
  out.epoch = owner->geometryEpoch();
  out.from = initial;
  out.to = to;
  out.count = count;
  out.firstWorldHitStep = 0;
  out.hitNormal = {};
  out.hitVob = nullptr;
  out.worldClear = false;
  out.hasHitAtStep = false;
  if(count>4 && owner->world->capsuleBlockEmpty(*obj->shape,centerAt(1),centerAt(count))) {
    out.valid = true;
    out.worldClear = true;
    return;
    }
  if(count<=8) {
    CollisionWorld::CapsuleContact noContact;
    for(int i=1; i<=count; ++i) {
      Tempest::Vec3 normal;
      Interactive* vob = nullptr;
      if(owner->world->hasCollision(obj->shape.GetPtr(),centerAt(i),normal,vob,noContact)) {
        out.valid = true;
        out.firstWorldHitStep = i;
        out.hitNormal = normal;
        out.hitVob = vob;
        out.hasHitAtStep = true;
        return;
        }
      }
    out.valid = true;
    out.worldClear = true;
    }
  }

DynamicWorld::MoveCode DynamicWorld::NpcItem::tryMove(const Tempest::Vec3& to, CollisionTest& out, const MoveWorldPrefetch* prefetch) {
  if(!obj || obj->logical)
    return MoveCode::MC_Fail;

  resumeBody();
  resetVirtual();

  auto dp = to - obj->pos;
  if(isNpcMoveSkipped(dp)) {
    // skip-move
    return MoveCode::MC_Skip;
    }

  const auto from = obj->pos;
  auto code = implTryMove(to,obj->pos,out,false,nullptr,false,prefetch);
  switch(code) {
    case MoveCode::MC_Fail:
    case MoveCode::MC_Skip:
      return code;
    case MoveCode::MC_Partial:
      setPosition(out.partial);
      owner->bulletList->onMoveNpc(*obj,*owner->npcList,from);
      return MoveCode::MC_Partial;
    case MoveCode::MC_OK:
      implSetPosition(obj->pos);
      owner->npcList->onMove(*obj);
      owner->bulletList->onMoveNpc(*obj,*owner->npcList,from);
      return MoveCode::MC_OK;
    }
  return code;
  }

void DynamicWorld::NpcItem::resetVirtual() {
  if(obj!=nullptr)
    obj->virtualCharacter.reset();
  }

bool DynamicWorld::NpcItem::hasFloorBelow(const Tempest::Vec3& feet) const {
  if(obj==nullptr || obj->logical)
    return false;
  const auto from = feet + Tempest::Vec3(0,obj->groundOffset()+1.f,0);
  return owner->world->hasFloorBelowCached(from,DynamicWorld::worldHeight,landscapeMask,obj->floorHitCache);
  }

void DynamicWorld::NpcItem::setVirtualDiagnosticsEnabled(bool enabled) {
  if(obj==nullptr)
    return;
  obj->virtualDiagnosticsEnabled = enabled;
  if(enabled && obj->virtualDiagnosticMove==nullptr)
    obj->virtualDiagnosticMove = std::make_unique<CharacterVirtualDiagnostics::NpcMove>();
  if(!enabled)
    obj->virtualDiagnosticMove.reset();
  if(obj->virtualCharacter!=nullptr)
    obj->virtualCharacter->setDiagnosticsEnabled(enabled);
  }

bool DynamicWorld::NpcItem::virtualDiagnostics(CharacterVirtualDiagnostics& out) const {
  if(obj==nullptr || obj->virtualCharacter==nullptr || !obj->virtualCharacter->diagnostics(out))
    return false;
  if(obj->virtualDiagnosticMove!=nullptr)
    out.npcMove = *obj->virtualDiagnosticMove;
  return true;
  }

DynamicWorld::NpcItem::VirtualMoveResult DynamicWorld::NpcItem::moveVirtual(
    const Tempest::Vec3& displacement, uint64_t dt, float stepHeight, float maxSlope, float mass, Npc* culprit,
    bool limitStairAdvance, bool bounceOnSteepContact, bool standing) {
  return implMoveVirtual(displacement,dt,stepHeight,maxSlope,mass,culprit,false,limitStairAdvance,bounceOnSteepContact,
                         standing);
  }

DynamicWorld::NpcItem::VirtualMoveResult DynamicWorld::NpcItem::carryVirtual(uint64_t dt, Npc* culprit) {
  return implMoveVirtual({},dt,0,0,0,culprit,true);
  }

DynamicWorld::NpcItem::VirtualMoveResult DynamicWorld::NpcItem::implMoveVirtual(
    const Tempest::Vec3& displacement, uint64_t dt, float stepHeight, float maxSlope, float mass, Npc* culprit, bool carry,
    bool limitStairAdvance, bool bounceOnSteepContact, bool standing) {
  VirtualMoveResult result;
  if(obj==nullptr)
    return result;
  result.position = obj->pos;
  if(obj->logical || !obj->enable || (carry && obj->virtualCharacter==nullptr))
    return result;
  resumeBody();
  if(obj->virtualCharacter==nullptr) {
    obj->virtualCharacter = owner->world->createVirtualCharacter(obj->radius,obj->h,obj->pos);
    obj->virtualCharacter->setUserPointer(obj);
    obj->virtualCharacter->setDiagnosticsEnabled(obj->virtualDiagnosticsEnabled);
    }

  const auto initial = obj->pos;
  PhysicsDemand::Query query(owner->demand(),carry ? "carry" : "move",initial,initial+displacement,obj->radius);
  auto* npcDiagnostic = carry ? nullptr : obj->virtualDiagnosticMove.get();
  if(npcDiagnostic!=nullptr) {
    const auto sequence = npcDiagnostic->sequence+1;
    *npcDiagnostic = {};
    npcDiagnostic->sequence = sequence;
    npcDiagnostic->dt = dt;
    npcDiagnostic->initial = initial;
    npcDiagnostic->requested = displacement;
    }
  // Every character retains its legacy ellipsoid. Movement is sequential, so
  // each sweep sees the latest position of the other characters, including the
  // hero, without applying impulses or moving a neighbour through world walls.
  auto clipNpc = [&](const Tempest::Vec3& target, bool& clipped,
                     CharacterVirtualDiagnostics::NpcCollision* diagnosticCollision) {
    if(target==initial)
      return initial;
    auto& obstacles = owner->npcList->clipObstacles;
    obstacles.clear();
    const float loX = std::min(initial.x,target.x);
    const float hiX = std::max(initial.x,target.x);
    const float loZ = std::min(initial.z,target.z);
    const float hiZ = std::max(initial.z,target.z);
    const float loY = std::min(initial.y,target.y);
    const float hiY = std::max(initial.y,target.y);
    const float maxReachXZ = obj->maxRXZ+owner->npcList->maxRXZ;
    const auto consider = [&](NpcBody* other) {
      if(other==nullptr || other==obj || !other->enable || other->walk)
        return;
      const float reachXZ = obj->maxRXZ+other->maxRXZ;
      const float reachY = obj->maxRY+other->maxRY;
      if(other->pos.x<loX-reachXZ || other->pos.x>hiX+reachXZ ||
         other->pos.z<loZ-reachXZ || other->pos.z>hiZ+reachXZ ||
         other->pos.y<loY-reachY || other->pos.y>hiY+reachY)
        return;
      Tempest::Vec3 normal;
      float depth = 0;
      owner->npcList->hasCollision(*obj,*other,normal,depth);
      obstacles.push_back({other,depth});
      };
    if(owner->npcList->cells) {
      auto& slots = owner->npcList->querySlots;
      owner->npcList->cells->candidatesBox(loX-maxReachXZ,hiX+maxReachXZ,loZ-maxReachXZ,hiZ+maxReachXZ,slots);
      for(auto slot:slots)
        consider(owner->npcList->body[slot].body);
      } else {
      for(const auto& record:owner->npcList->body)
        consider(record.body);
      }
    owner->npcList->visitFrozen(loX-maxReachXZ,hiX+maxReachXZ,loZ-maxReachXZ,hiZ+maxReachXZ,
                                [&](NpcBody& other) { consider(&other); });
    const auto delta = target-initial;
    if(obstacles.empty())
      return initial+delta;
    const int count = std::max(1,int(std::ceil(delta.length()/std::max(obj->stepSz*0.5f,1.f))));
    auto accepted = initial;
    for(int i=1;i<=count;++i) {
      obj->setPosition(initial+delta*(float(i)/float(count)));
      for(auto& obstacle:obstacles) {
        Tempest::Vec3 normal;
        float depth = 0;
        owner->npcList->hasCollision(*obj,*obstacle.body,normal,depth);
        if(depth>obstacle.depth+0.01f) {
          result.collision.npc = obstacle.body->toNpc();
          result.collision.npcCol = depth;
          result.collision.normal = Tempest::Vec3::normalize(normal);
          Tempest::Vec3 opposing(normal.x,0,normal.z);
          if(opposing.quadLength()>0.f) {
            opposing = Tempest::Vec3::normalize(opposing);
            if(Tempest::Vec3::dotProduct(opposing,displacement)>0.f)
              opposing = -opposing;
            if(Tempest::Vec3::dotProduct(opposing,displacement)<
               Tempest::Vec3::dotProduct(result.obstacleNormal,displacement)) {
              result.obstacleNormal = opposing;
              result.obstacleNpc = obstacle.body->toNpc();
              result.obstacleDynamic = false;
              }
            }
          if(diagnosticCollision!=nullptr) {
            diagnosticCollision->npc = obstacle.body->toNpc();
            diagnosticCollision->position = obstacle.body->pos;
            diagnosticCollision->normal = result.collision.normal;
            diagnosticCollision->testedPosition = obj->pos;
            diagnosticCollision->allowedDepth = obstacle.depth;
            diagnosticCollision->rejectedDepth = depth;
            }
          clipped = true;
          break;
          }
        // An overlap after a teleport may separate, but it cannot transfer to
        // another neighbour or grow again after the characters have separated.
        obstacle.depth = std::min(obstacle.depth,depth);
        }
      if(clipped)
        break;
      accepted = obj->pos;
      }
    obj->setPosition(initial);
    return accepted;
    };
  bool requestClipped = false;
  Tempest::Vec3 requested = displacement;
  if(!carry)
    requested = clipNpc(initial+displacement,requestClipped,
                        npcDiagnostic!=nullptr ? &npcDiagnostic->requestCollision : nullptr)-initial;
  auto moved = carry ? obj->virtualCharacter->carry(dt) :
                       obj->virtualCharacter->move(requested,dt,stepHeight,maxSlope,mass,culprit,limitStairAdvance,standing);
  if(carry && !moved.supportMoved)
    return result;
  // A platform can transport the character even with zero requested velocity.
  if(carry && owner->demand().enabled())
    PhysicsDemand::Query(owner->demand(),"support-path",initial,moved.position,obj->radius);
  bool resolvedClipped = false;
  clipNpc(moved.position,resolvedClipped,npcDiagnostic!=nullptr ? &npcDiagnostic->resolvedCollision : nullptr);
  // Jolt may have slid around a wall or stepped up: an interpolated point on
  // the chord to that endpoint is not necessarily clear of world geometry.
  // If that resolved motion hits an NPC, retain the known-safe starting feet.
  // A capsule can still touch the edge while its feet have already crossed
  // beyond all world collision. Keep the legacy fall guard's vertical floor
  // query: a lower landing is allowed, a bottomless step is not. Test the
  // resolved endpoint too, since wall sliding can change the requested X/Z.
  const auto candidate = resolvedClipped ? initial : moved.position;
  const CollisionWorld::VirtualCharacter* floorSupport =
      (!resolvedClipped && moved.grounded) ? obj->virtualCharacter.get() : nullptr;
  const Tempest::Vec3 floorFrom(candidate.x,std::max(initial.y,candidate.y)+obj->groundOffset()+1.f,candidate.z);
  const bool preFall = !owner->world->hasFloorBelowCachedWithSupport(
      floorFrom,DynamicWorld::worldHeight,landscapeMask,obj->floorHitCache,floorSupport);
  const auto accepted = preFall ? initial : candidate;
  if(preFall) {
    result.collision.preFall = true;
    result.collision.normal = displacement;
    }
  if(npcDiagnostic!=nullptr) {
    npcDiagnostic->clippedRequest = requested;
    npcDiagnostic->nativePosition = moved.position;
    npcDiagnostic->accepted = accepted;
    npcDiagnostic->requestClipped = requestClipped;
    npcDiagnostic->resolvedClipped = resolvedClipped;
    }
  if(resolvedClipped || preFall) {
    obj->virtualCharacter->setPosition(accepted);
    if(!carry) {
      const auto support = obj->virtualCharacter->move({},0,stepHeight,maxSlope,mass,culprit);
      moved.groundNormal = support.groundNormal;
      moved.groundVelocity = support.groundVelocity;
      moved.grounded = support.grounded;
      moved.steep = support.steep;
      }
    }
  if(accepted!=initial) {
    implSetPosition(accepted);
    owner->npcList->onMove(*obj);
    }
  owner->bulletList->onMoveNpc(*obj,*owner->npcList,initial);
  result.position = accepted;
  result.velocity = moved.velocity;
  const auto blocked = moved.position-accepted;
  if(blocked.quadLength()>0.0001f) {
    const auto normal = Tempest::Vec3::normalize(blocked);
    const float into = Tempest::Vec3::dotProduct(result.velocity,normal);
    if(into>0.f)
      result.velocity -= normal*into;
    }
  result.groundNormal = moved.groundNormal;
  result.groundVelocity = moved.groundVelocity;
  result.grounded = moved.grounded;
  result.steep = moved.steep;
  result.steepContact = moved.steepContact;
  result.steepContactNormal = moved.steepContactNormal;
  if(Tempest::Vec3::dotProduct(moved.obstacleNormal,displacement)<
     Tempest::Vec3::dotProduct(result.obstacleNormal,displacement)) {
    result.obstacleNormal = moved.obstacleNormal;
    result.obstacleDynamic = moved.obstacleDynamic;
    result.obstacleNpc = nullptr;
    }
  result.blocked = preFall;
  result.supportMoved = moved.supportMoved;
  const Tempest::Vec3 horizontal(displacement.x,0,displacement.z);
  const float desiredLength = horizontal.length();
  if(!isNpcMoveSkipped(displacement) && desiredLength>0.1f) {
    const float advancement = Tempest::Vec3::dotProduct(accepted-initial,horizontal)/desiredLength;
    result.advancementRatio = advancement/desiredLength;
    result.blocked |= advancement<=std::max(0.1f,desiredLength*0.1f);
    // Keep neighbour clipping and charge callbacks on their existing path.
    // World sliding can retain half the requested advance, so the old ten
    // percent stall test alone never asks a monster to use its native bounce.
    const bool steepBlocked = bounceOnSteepContact && moved.grounded && moved.steepContact &&
                              !requestClipped && !resolvedClipped && !preFall && result.advancementRatio<.6f;
    result.blocked |= steepBlocked;
    if(result.blocked && !requestClipped && !resolvedClipped && !preFall) {
      result.collision.landCol = true;
      result.collision.normal = steepBlocked ? moved.steepContactNormal :
                                              Tempest::Vec3::normalize(accepted-initial-horizontal);
      }
    }
  if(npcDiagnostic!=nullptr) {
    npcDiagnostic->blocked = result.blocked;
    npcDiagnostic->steepContact = result.steepContact;
    npcDiagnostic->steepContactNormal = result.steepContactNormal;
    npcDiagnostic->advancementRatio = result.advancementRatio;
    }
  return result;
  }

DynamicWorld::MoveCode DynamicWorld::NpcItem::implTryMove(const Tempest::Vec3& to, const Tempest::Vec3& pos0, CollisionTest& out,
                                                          bool groupWorldQueries, int* blockedStep, bool stopOnFirstHit,
                                                          const MoveWorldPrefetch* prefetch) {
  const auto initial = pos0; // avoid self-reference
  const auto dp      = to-initial;
  if(!std::isfinite(dp.x) || !std::isfinite(dp.y) || !std::isfinite(dp.z))
    return MC_Fail;
  PhysicsDemand::Query query(owner->demand(),"try-move",initial,to,obj->radius);

  const int count = computeMoveSubdivisions(dp, obj->stepSz, obj->h);

  const bool usePrefetch = prefetch!=nullptr && prefetch->valid &&
                           prefetch->epoch==owner->geometryEpoch() &&
                           prefetch->from==initial && prefetch->to==to &&
                           prefetch->count==count && !out.trackBodyImpact && !stopOnFirstHit;

  float skipNpc    = 0;
  bool  skipLnd    = false;
  bool  secondPass = false;
  int   blockEnd   = 1; // The first point, including its collision retry, stays native.
  bool  worldEmpty = false;
  const auto pointAt = [&](int i) { return initial + dp*(float(i)/float(count)); };
  const auto hasForbiddenHit = [&](bool skipWorld) {
    Tempest::Vec3 normal;
    Npc*          hitNpc = nullptr;
    float         npcCol = 0.f;
    if(owner->npcList->hasCollision(*this,normal,hitNpc,npcCol) && npcCol>skipNpc)
      return true;
    if(!skipLnd && !skipWorld && obj->shape!=nullptr) {
      Interactive* vob = nullptr;
      CollisionWorld::CapsuleContact contact;
      if(owner->world->hasCollision(obj->shape.GetPtr(),obj->centerPosition(),normal,vob,contact))
        return true;
      }
    return false;
    };
  for(int i=1; i<=count; ++i) {
    if(i==2 && blockedStep!=nullptr && *blockedStep>2 && *blockedStep<=count) {
      // The first sample has established the overlap allowances for this angle.
      // A forbidden contact at any later native sample precludes MC_OK, even if
      // an earlier sample would have stopped the trial. A miss proves nothing.
      obj->setPosition(pointAt(*blockedStep));
      if(stopOnFirstHit) {
        if(hasForbiddenHit(false))
          return MoveCode::MC_Fail;
        } else {
        CollisionTest hit;
        if(owner->hasCollision(*this,hit) && (hit.npcCol>skipNpc || (hit.landCol && !skipLnd)))
          return MoveCode::MC_Fail;
        }
      }
    const auto pos = pointAt(i);
    obj->setPosition(pos);

    if(stopOnFirstHit) {
      if(i==1 && secondPass) {
        if((skipNpc>=out.npcCol) && (!out.landCol || skipLnd))
          continue;
        if(blockedStep!=nullptr)
          *blockedStep=1;
        return MoveCode::MC_Fail;
        }
      if(i>1) {
        if(!skipLnd && groupWorldQueries && i>blockEnd) {
          constexpr int blockSize = 32;
          blockEnd = i+std::min(count-i,blockSize-1);
          worldEmpty = false;
          if(blockEnd-i==blockSize-1 && obj->shape!=nullptr) {
            auto endCenter = initial+dp*(float(blockEnd)/float(count));
            endCenter.y += obj->groundOffset();
            worldEmpty = owner->world->capsuleBlockEmpty(*obj->shape,obj->centerPosition(),endCenter);
            }
          }
        if(!hasForbiddenHit(worldEmpty))
          continue;
        if(blockedStep!=nullptr)
          *blockedStep=i;
        out.partial = initial + dp*(float(i-1)/float(count));
        obj->setPosition(out.partial);
        return MoveCode::MC_Partial;
        }
      }

    if(groupWorldQueries && i>blockEnd) {
      constexpr int blockSize = 32;
      blockEnd = i+std::min(count-i,blockSize-1);
      worldEmpty = false;
      if(blockEnd-i==blockSize-1 && obj->shape!=nullptr) {
        auto endCenter = initial+dp*(float(blockEnd)/float(count));
        endCenter.y += obj->groundOffset();
        worldEmpty = owner->world->capsuleBlockEmpty(*obj->shape,obj->centerPosition(),endCenter);
        }
      }
    bool hit = false;
    if(usePrefetch && (prefetch->worldClear || (prefetch->hasHitAtStep && i<=prefetch->firstWorldHitStep))) {
      if(prefetch->worldClear || i<prefetch->firstWorldHitStep) {
        hit = owner->hasCollision(*this,out,true);
        } else {
        out.normal = Tempest::Vec3();
        owner->npcList->hasCollision(*this,out.normal,out.npc,out.npcCol);
        out.normal = Tempest::Vec3::normalize(prefetch->hitNormal);
        out.vob = prefetch->hitVob;
        out.landCol = true;
        hit = true;
        }
      } else {
      hit = owner->hasCollision(*this,out,worldEmpty);
      }
    if(!hit)
      continue;

    if((skipNpc>=out.npcCol) && (!out.landCol || skipLnd))
      continue;

    if(i>1) {
      // moved a bit
      if(blockedStep!=nullptr)
        *blockedStep=i;
      out.partial = initial + dp*(float(i-1)/float(count));
      obj->setPosition(out.partial);
      return MoveCode::MC_Partial;
      }

    obj->setPosition(initial);
    if(i==1 && !secondPass) {
      // maybe we were stuck into something(npc) from the start?
      CollisionTest tmpOut = {};
      if(owner->hasCollision(*this,tmpOut)) {
        skipNpc    = tmpOut.npcCol;
        skipLnd    = tmpOut.landCol;
        secondPass = true;
        i          = 0;
        continue;
        }
      }

    if(blockedStep!=nullptr)
      *blockedStep=1;
    return MoveCode::MC_Fail;
    }
  return MoveCode::MC_OK;
  }

bool DynamicWorld::NpcItem::hasCollision() const {
  if(!hasBody())
    return false;
  CollisionTest info;
  return owner->hasCollision(*this,info);
  }
