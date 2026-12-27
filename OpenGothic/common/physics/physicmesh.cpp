#include "physicmesh.h"
#include "resources.h"
#include "physics/dynamicworld.h"
#include "loadprobe.h"

#include "graphics/mesh/attachbinder.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/protomesh.h"

PhysicMesh::PhysicMesh(const ProtoMesh& proto, DynamicWorld& owner, bool movable,const Tempest::Matrix4x4& pos)
  :ani(&proto) {
  LoadProbe::Vobs::Scope probe("physics_mesh");

  for(auto& i:proto.attach) {
    DynamicWorld::Item physic;
    if(movable)
      physic = owner.addMovableObj(i.shape.get(),pos,proto.fname); else
      physic = owner.addStaticObj (i.shape.get(),pos,proto.fname);
    sub.emplace_back(std::move(physic));
    }
  }

bool PhysicMesh::isEmpty() const {
  return sub.empty();
  }

void PhysicMesh::setObjMatrix(const Tempest::Matrix4x4& obj) {
  implSetObjMatrix(obj,skeleton==nullptr ? nullptr : skeleton->tr.data());
  }

void PhysicMesh::bindPlatform(const std::string& key,const Tempest::Matrix4x4& pose) {
  for(size_t i=0;i<sub.size();++i)
    sub[i].bindPlatform(key+"/"+std::to_string(i),pose);
  }

void PhysicMesh::setSkeleton(const Skeleton* sk) {
  skeleton = sk;
  if(ani!=nullptr && skeleton!=nullptr)
    binder=Resources::bindMesh(*ani,*skeleton);
  }

void PhysicMesh::setPose(const Pose& p) {
  implSetObjMatrix(Tempest::Matrix4x4::mkIdentity(),p.transform());
  }

void PhysicMesh::implSetObjMatrix(const Tempest::Matrix4x4 &mt, const Tempest::Matrix4x4* tr) {
  const size_t binds = (binder==nullptr ? 0 : binder->bind.size());
  for(size_t i=0; i<binds; ++i) {
    if(ani->submeshId[i].subId!=0)
      continue;
    auto id  = binder->bind[i];
    auto mat = mt;
    if(id<skeleton->tr.size())
      mat = tr[id];
    sub[ani->submeshId[i].id].setObjMatrix(mat);
    }
  for(size_t i=binds; i<sub.size(); ++i)
    sub[i].setObjMatrix(mt);
  }

void PhysicMesh::setInteractive(Interactive* it) {
  for(auto& i:sub)
    i.setInteractive(it);
  }

void PhysicMesh::setPayloadPtr(void* it) {
  for(auto& i:sub)
    i.setPayloadPtr(it);
  }
