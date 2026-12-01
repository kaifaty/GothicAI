#pragma once

#include <Tempest/Vec>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Next-gen hair strand format GRM2 (with transparent GRM1 upgrade) for vertex-pulling SSBO rendering,
// 2D-LOD (strand count x segment stride + per-group fade + Cap Mesh), and future Skin Attachment / GPU physics.
// Specification: reports/render-features/2026-12-01-hair-next-gen/README.md.

enum class HairGroupKind : uint8_t {
  HairCrown   = 0, // rigid / semi-rigid crown and combed base
  HairDynamic = 1, // ponytail, loose long locks, bangs (simulated in H2)
  HairShort   = 2, // short temple / nape hairs
  Beard       = 3, // beard & moustache (skin-attached in H1)
  Stubble     = 4, // short stubble (fades out at 1.2..1.6 m)
  Brows       = 5, // optional strand eyebrows
  Count
  };

enum class HairAttachMode : uint8_t {
  Rigid          = 0,
  SkinAttached   = 1,
  GuideSimulated = 2,
  };

// Compact 16-byte GPU strand point in the shared read-only SSBO (no ribbon edge duplication, no IBO).
// Positions are stored in fp16 cm relative to HairAssetCpu::bboxCenter (<= 0.031 mm step within 64 cm radius).
struct HairPointGpu final {
  uint32_t posXY   = 0; // packHalf2x16(pos.xy - bboxCenter.xy)
  uint32_t posZW   = 0; // packHalf2x16(pos.z  - bboxCenter.z, halfWidthCm)
  uint32_t tanVis  = 0; // oct16(tangent) [0..15] | visibility8 [16..23] | tipWeight8 [24..31]
  uint32_t nrmTint = 0; // oct16(surfaceNormal) [0..15] | tint8 [16..23] | groupAndFlags8 [24..31]
  };
static_assert(sizeof(HairPointGpu) == 16, "HairPointGpu must be 16 bytes for SSBO layout");

// Compact 8-byte per-strand metadata in GPU SSBO.
struct HairStrandMetaGpu final {
  uint16_t guide0      = 0; // guide strand index (or face triId for SkinAttached)
  uint16_t guide1      = 0; // secondary guide strand index
  uint8_t  guideWeight = 0; // 0..255 blend weight (or baryU for SkinAttached)
  uint8_t  randId      = 0; // 0..255 stable per-strand random ID (dither phase + highlight variation)
  uint8_t  baryV       = 0; // 0..255 baryV for SkinAttached
  uint8_t  clumpRadius = 0; // 0..255 tenths of mm (up to 25.5 mm) for wet clumping
  };
static_assert(sizeof(HairStrandMetaGpu) == 8, "HairStrandMetaGpu must be 8 bytes for SSBO layout");

// Active face triangle referenced by SkinAttached strands (Phase H1).
// Vertex indices address GltfHeadMesh::mesh.positions (logical vertices deformed by FaceRig).
struct HairSkinTri final {
  uint32_t v0 = 0;
  uint32_t v1 = 0;
  uint32_t v2 = 0;
  };
static_assert(sizeof(HairSkinTri) == 12, "HairSkinTri must be 12 bytes");

// Guide strand header for Phase H2 GPU XPBD/FTL physics (matches HairGuideDescGpu in hair_common.glsl).
struct HairGuideDesc final {
  uint32_t firstPoint     = 0;   // index into guidePoints
  uint16_t pointCount     = 0;   // 2..16 (<= MaxGuidePoints)
  uint16_t groupIndex     = 0;   // owning group index
  float    stiffnessScale = 1.f; // per-guide shape stiffness scale
  float    dampingScale   = 1.f; // per-guide damping scale
  };
static_assert(sizeof(HairGuideDesc) == 16, "HairGuideDesc must be 16 bytes");

// Guide rest point in head local space (cm) + per-point stiffness [0..1] (matches vec4 guideRest[] in hair_sim.comp).
struct HairGuideRestPoint final {
  float x         = 0.f;
  float y         = 0.f;
  float z         = 0.f;
  float stiffness = 1.f; // 1.0 at root (pinned), decays smoothly toward tip
  };
static_assert(sizeof(HairGuideRestPoint) == 16, "HairGuideRestPoint must be 16 bytes");

struct HairGroupDesc final {
  HairGroupKind  kind            = HairGroupKind::HairCrown;
  HairAttachMode attach          = HairAttachMode::Rigid;
  uint32_t       firstStrand     = 0;
  uint32_t       strandCount     = 0;
  uint32_t       firstPoint      = 0;
  uint32_t       pointsPerStrand = 0; // 2..32
  float          meanWidthCm     = 0.015f;
  float          meanLengthCm    = 10.f;
  float          lodFadeStartM   = 8.f;
  float          lodFadeEndM     = 11.f;
  };

struct HairAssetCpu final {
  static constexpr uint32_t Version2       = 2;
  static constexpr uint32_t MaxGroups      = 16;
  static constexpr uint32_t MaxStrands     = (1u << 22);
  static constexpr uint32_t MaxPointsPerSt = 32;
  static constexpr uint32_t MaxSkinTris    = 65534u;
  static constexpr uint16_t UnboundSkinTri = 0xFFFFu;
  static constexpr uint32_t MaxGuides      = 4096u;
  static constexpr uint32_t MaxGuidePoints = 16u;
  static constexpr uint16_t UnboundGuide   = 0xFFFFu;

  std::string                    materialName;
  std::string                    capMeshRelPath; // optional relative path to LOD3 cap GLB
  Tempest::Vec3                  bboxMin    = Tempest::Vec3(0);
  Tempest::Vec3                  bboxMax    = Tempest::Vec3(0);
  Tempest::Vec3                  bboxCenter = Tempest::Vec3(0);
  float                          bboxRadius = 0.f;
  uint32_t                       sourceVersion = 0; // 1 for upgraded GRM1, 2 for native GRM2

  std::vector<HairGroupDesc>      groups;
  std::vector<HairPointGpu>       points;
  std::vector<HairStrandMetaGpu>  strands;
  std::vector<HairSkinTri>        skinTris;    // optional Phase H1 active face triangles
  std::vector<HairGuideDesc>      guides;      // optional Phase H2 physics guide descriptors
  std::vector<HairGuideRestPoint> guidePoints; // optional Phase H2 guide rest points

  bool   hasSkinAttach() const { return !skinTris.empty(); }
  bool   hasGuides()     const { return !guides.empty() && !guidePoints.empty(); }
  size_t gpuByteSize() const {
    return points.size() * sizeof(HairPointGpu) +
           strands.size() * sizeof(HairStrandMetaGpu) +
           guides.size() * sizeof(HairGuideDesc) +
           guidePoints.size() * sizeof(HairGuideRestPoint);
    }

  static HairAssetCpu load(const std::filesystem::path& path, float share = 1.f);
  static void         saveGrm2(const std::filesystem::path& path, const HairAssetCpu& asset);

  // Exact IEEE-754 float32 <-> float16 and octahedral 8+8-bit normal/tangent encoding (matches hair_common.glsl).
  static uint16_t      packHalf(float value);
  static float         unpackHalf(uint16_t bits);
  static uint32_t      packHalf2x16(float x, float y);
  static Tempest::Vec2 unpackHalf2x16(uint32_t bits);
  static uint16_t      packOct16(const Tempest::Vec3& dir);
  static Tempest::Vec3 unpackOct16(uint16_t bits);

  static void          defaultFadeRange(HairGroupKind kind, float& startM, float& endM);
  };
