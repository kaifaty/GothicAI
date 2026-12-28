#pragma once

#include "dynamicworldtypes.h"

class Pose;
class ProtoMesh;
class Skeleton;
class AttachBinder;

class PhysicMesh final {
  public:
    PhysicMesh()=default;
    PhysicMesh(const ProtoMesh& proto, DynamicWorld& owner, bool movable,
               const Tempest::Matrix4x4& initial=Tempest::Matrix4x4::mkIdentity());

    size_t probeCpuBytes() const { return sub.capacity()*sizeof(sub[0]); }
    bool   isEmpty() const;

    void   setObjMatrix  (const Tempest::Matrix4x4& m);
    void   bindPlatform(const std::string& key,const Tempest::Matrix4x4& pose);
    void   setSkeleton   (const Skeleton* sk);
    void   setPose       (const Pose&      p);
    void   setInteractive(Interactive* it);
    void   setPayloadPtr (void*        it);

  private:
    void   implSetObjMatrix(const Tempest::Matrix4x4& mt, const Tempest::Matrix4x4* tr);

    std::vector<DynamicWorldTypes::Item> sub;
    const ProtoMesh*                ani=nullptr;
    const Skeleton*                 skeleton=nullptr;
    const AttachBinder*             binder=nullptr;
  };
