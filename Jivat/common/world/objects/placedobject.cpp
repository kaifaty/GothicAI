#include "placedobject.h"

#include <Tempest/Log>
#include <Tempest/Vec>

#include "world/voblayer.h"
#include "world/scenecomponents.h"
#include "world/world.h"
#include "loadprobe.h"
#include "game/serialize.h"

using namespace Tempest;

PlacedObject::PlacedObject(World& owner)
  : world(owner) {
  }

PlacedObject::PlacedObject(const WorldEntities::SceneEntry* ownerPose, World& owner, const WorldEntities::SceneEntry& row, Flags flags)
  : world(owner), role(row.role), layerObject(VobLayer::isAdded(row)),
    neighbourObject((flags & Neighbour)!=None), addonObject((flags & Addon)!=None), runtimeHandle(row.handle),
    placement(row.placement) {
  auto matrix=[](const WorldEntities::SceneEntry& i) {
    const auto& r=i.rotation;
    return Matrix4x4(r[0].x,r[1].x,r[2].x,i.position.x,
                     r[0].y,r[1].y,r[2].y,i.position.y,
                     r[0].z,r[1].z,r[2].z,i.position.z,
                     0,0,0,1);
    };
  pos=matrix(row);
  local=pos;
  if(ownerPose) {
    local=matrix(*ownerPose);
    local.inverse();
    local.mul(pos);
    }
  }

PlacedObject::~PlacedObject() {
  }

Vec3 PlacedObject::position() const {
  const auto& p = transform();
  return Vec3(p.at(3,0),p.at(3,1),p.at(3,2));
  }

void PlacedObject::setGlobalTransform(const Matrix4x4& p) {
  // The input can refer to the current transform; copy it before releasing the override.
  pos   = p;
  clearPhysicsTransform();
  local = pos;

  if(parent!=nullptr) {
    auto m = parent->transform();
    m.inverse();
    m.mul(local);
    local = m;
    }
  }

void PlacedObject::setLocalTransform(const Matrix4x4& p) {
  local = p;
  recalculateTransform();
  }

bool PlacedObject::setMobState(std::string_view, int32_t) {
  return true;
  }

void PlacedObject::moveEvent() {
  }

void PlacedObject::physicsMoveEvent() {
  moveEvent();
  }

bool PlacedObject::hasDynamicBody() const {
  return false;
  }

void PlacedObject::setPhysicsTransformValue(const Matrix4x4& p) {
  if(!physicsPos)
    physicsPos = std::make_unique<Matrix4x4>(p);
  else
    *physicsPos = p;
  }

void PlacedObject::setPhysicsTransform(const Matrix4x4& p) {
  // Simulation never rewrites the authored/save pose or relative placement.
  setPhysicsTransformValue(p);
  physicsMoveEvent();
  world.scene().move(*this,true);
  }

void PlacedObject::fillAttachmentSnapshot(AttachmentSnapshot& out) const {
  out.zenId = runtimeHandle;
  out.parentZenId = parent!=nullptr ? parent->runtimeHandle : uint32_t(-1);
  out.transform = transform();
  }

bool PlacedObject::isDynamic() const {
  return false;
  }

float PlacedObject::extendedSearchRadius() const {
  return 0;
  }

void PlacedObject::recalculateTransform() {
  auto old = position();
  clearPhysicsTransform();
  if(parent!=nullptr) {
    pos = parent->transform();
    pos.mul(local);
    } else {
    pos = local;
    }
  if(old!=position() && !isDynamic() && role>=WorldEntities::Role::Target && role<=WorldEntities::Role::Ladder)
    world.invalidateVobIndex();
  moveEvent();
  world.scene().move(*this);
  }

void PlacedObject::save(Serialize& fout) const {
  fout.setEntry("worlds/",fout.worldName(),"/placements/",placement.path,"/transform");
  fout.write(pos,local);
  }

void PlacedObject::load(Serialize& fin) {
  if(!fin.setEntry("worlds/",fin.worldName(),"/placements/",placement.path,"/transform"))
    throw std::runtime_error("Missing transform: "+placement.path);
  fin.read(pos,local);
  clearPhysicsTransform();
  moveEvent();
  world.scene().move(*this);
  }

size_t PlacedObject::probeBaseBytes() const {
  // Include the derived object's inline storage, including ObjVisual's pose arrays.
  size_t bytes=sizeof(PlacedObject);
#if defined(__APPLE__)
  bytes=malloc_size(dynamic_cast<const void*>(this));
#elif defined(__GLIBC__)
  bytes=malloc_usable_size(const_cast<void*>(dynamic_cast<const void*>(this)));
#endif
  bytes+=placement.path.capacity();
  if(physicsPos)
    bytes+=sizeof(Matrix4x4);
  return bytes;
  }
