#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include "gltfmesh.h"
#include "ikmath.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

class RenderRig;
class Skeleton;
struct FaceRigSharedCacheContract;

// CPU Dual-Quaternion Skinning (Kavan 2008) for glTF heads with JOINTS_0/WEIGHTS_0.
// Runs inside FaceRig AFTER facial blendshapes and eye rotation so a modular head's neck/jaw rim
// shares exact coordinates, normals, and DQS weights with the GPU-skinned RenderRig body (0 mm seam).
class HeadSkin final {
  public:
    void setup(const GltfHeadMesh* head);
    void bindSkeleton(const Skeleton* skel, const RenderRig* rig, size_t headSourceBone);
    // Override whether the bound body uses DQS (set automatically by bindSkeleton from rig!=nullptr).
    void setBodyUsesDqs(bool on);
    // Compute head-local relative bone transforms from the live world head frame and body palette.
    // Returns true when the relative neck pose changed since the last applied frame.
    bool updatePose(const Tempest::Matrix4x4& headWorldFrame, const Tempest::Matrix4x4* bodyPalette, size_t bodyCount);
    // Directly supply precomputed head-local relative bone transforms (unit tests / offline tools).
    bool setRelativePose(const Tempest::Matrix4x4* relBones, size_t count);
    void markShown();

    bool hasSkin()  const { return head!=nullptr && shared!=nullptr && !shared->skinnedVerts.empty(); }
    bool isActive() const { return hasSkin() && nonIdentity; }
    bool isDirty()  const { return hasSkin() && poseDirty; }
    bool isSkinnedVertex(uint32_t v) const {
      return shared!=nullptr && v<shared->vertSkinned.size() && shared->vertSkinned[v]!=0;
      }
    const std::vector<uint32_t>& skinnedVertices() const {
      static const std::vector<uint32_t> empty;
      return shared!=nullptr ? shared->skinnedVerts : empty;
      }

    void deformVertex(uint32_t v, Tempest::Vec3& p, Tempest::Vec3& n) const;

  private:
    friend struct FaceRigSharedCacheContract;

    struct SharedTable final {
      std::vector<uint8_t>  vertSkinned;
      std::vector<uint32_t> skinnedVerts;

      size_t memoryBytes() const noexcept {
        return sizeof(*this)
             + vertSkinned.capacity()  * sizeof(uint8_t)
             + skinnedVerts.capacity() * sizeof(uint32_t);
        }
      };

    struct JointPose final {
      Tempest::Matrix4x4 mat = Tempest::Matrix4x4::mkIdentity();
      IkMath::Quat       quat;  // unit delta rotation quaternion (orthonormalized 3x3 of mat)
      };

    static std::shared_ptr<const SharedTable> buildSharedTable(const GltfHeadMesh& h, size_t& bytes);
    static JointPose makeJointPose(const Tempest::Matrix4x4& m);
    void             applyJoint(size_t j, const Tempest::Matrix4x4& m, const Tempest::Matrix4x4& id,
                                bool& anyNonId, bool& anyDiff);
    bool             applyRelative(const Tempest::Matrix4x4* next, size_t nextCount);

    const GltfHeadMesh*                  head = nullptr;
    std::shared_ptr<const SharedTable>   shared;
    std::vector<size_t>                  boneIdx;          // joint -> body skeleton bone index (size_t(-1) if unbound)
    std::vector<Tempest::Matrix4x4>      invBindSockBind;  // inv(M_bone_bind[j]) * M_sock_bind
    std::vector<JointPose>               pose;
    std::vector<Tempest::Matrix4x4>      shownMat;
    bool                                 bodyUsesDqs = false;
    bool                                 nonIdentity = false;
    bool                                 poseDirty   = false;
  };
