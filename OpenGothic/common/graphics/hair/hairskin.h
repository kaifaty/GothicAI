#pragma once

#include "hairformat.h"
#include "gltfmesh.h"

#include <Tempest/Vec>

#include <cstdint>
#include <vector>

// Phase H1 Skin Attachment: binds beard, stubble, and brow strands to logical triangles of GltfHeadMesh
// and evaluates per-triangle displacement + orthonormal frame rotation from FaceRig each frame.
// Specification: reports/render-features/2026-12-01-hair-next-gen/README.md (section 4.3).

// Per-active-triangle GPU deformation record uploaded into HairRenderer's skin SSBO (48 bytes, std430-aligned).
// Matches HairSkinTriGpu in OpenGothic/shader/hair/hair_common.glsl.
struct HairSkinTriGpu final {
  Tempest::Vec4 dA_qx; // xyz: pos[v0] - rest[v0] (cm), w: rotQuat.x (canonical qw >= 0)
  Tempest::Vec4 dB_qy; // xyz: pos[v1] - rest[v1] (cm), w: rotQuat.y
  Tempest::Vec4 dC_qz; // xyz: pos[v2] - rest[v2] (cm), w: rotQuat.z
  };
static_assert(sizeof(HairSkinTriGpu) == 48, "HairSkinTriGpu must be 48 bytes for SSBO layout");

class HairSkin final {
  public:
    static constexpr float DefaultMaxBindDistCm = 1.5f;

    // Returns true for groups that should follow FaceRig by default when auto-binding legacy/unbaked grooms.
    static bool isFacialGroupKind(HairGroupKind kind);

    // Packs (baryU, baryV) in [0, 1] with baryU + baryV <= 1 into uint8 pair guaranteed to satisfy bu + bv <= 255.
    static void packBaryUV(float baryU, float baryV, uint8_t& outU, uint8_t& outV);

    // Closest point on triangle (a, b, c) with exact barycentric coordinates w0 + w1 + w2 = 1, wi >= 0.
    static Tempest::Vec3 closestPointOnTriangle(const Tempest::Vec3& p,
                                                const Tempest::Vec3& a,
                                                const Tempest::Vec3& b,
                                                const Tempest::Vec3& c,
                                                float& outW0, float& outW1, float& outW2);

    // Computes per-triangle vertex deltas and orthonormal tangent-frame rotation quaternion (rest -> curr).
    static HairSkinTriGpu computeTriTransform(const Tempest::Vec3& restA,
                                              const Tempest::Vec3& restB,
                                              const Tempest::Vec3& restC,
                                              const Tempest::Vec3& currA,
                                              const Tempest::Vec3& currB,
                                              const Tempest::Vec3& currC);

    // Evaluates all active skin triangles from FaceRig rest/current logical positions into `out`.
    // Returns the number of triangles evaluated (equals skinTris.size()).
    static size_t evaluate(const std::vector<HairSkinTri>&    skinTris,
                           const std::vector<Tempest::Vec3>&  restPositions,
                           const std::vector<Tempest::Vec3>&  currPositions,
                           std::vector<HairSkinTriGpu>&       out);

    // Exact CPU mirror of GLSL hairApplySkinAttach (for unit tests and validation).
    static void applyCpu(const HairSkinTriGpu& tri,
                         uint8_t               baryU,
                         uint8_t               baryV,
                         const Tempest::Vec3&  rootRest,
                         Tempest::Vec3&        localPos,
                         Tempest::Vec3&        localTan,
                         Tempest::Vec3&        localNrm);

    // Binds eligible facial groups (Beard, Stubble, Brows, or any group marked SkinAttached) of `asset`
    // to the nearest skin triangle of `head.mesh` using a uniform 3D spatial grid.
    // Compacts unique active triangles into `asset.skinTris` and writes (triIdx, baryU, baryV) into `asset.strands`.
    // Returns the number of bound strands.
    static uint32_t bindToHeadMesh(HairAssetCpu&       asset,
                                   const GltfHeadMesh& head,
                                   float               maxDistCm = DefaultMaxBindDistCm);
  };
