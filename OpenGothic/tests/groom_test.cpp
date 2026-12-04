// Pure CPU contract for GRM2/GRM1 hair format, fp16/oct16 packing, memory budget, and 2D-LOD
// (Phase H0: reports/render-features/2026-12-01-hair-next-gen/README.md).

#include "graphics/hair/hairformat.h"
#include "graphics/hair/hairhelmet.h"
#include "graphics/hair/hairlod.h"
#include "graphics/hair/hairphysics.h"
#include "graphics/hair/hairskin.h"
#include "graphics/hair/hairwetness.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
size_t checks = 0;

void require(bool cond, const std::string& msg) {
  ++checks;
  if(!cond)
    throw std::runtime_error(msg);
  }

struct TempDir {
  std::filesystem::path path;
  TempDir() {
    std::string pat = (std::filesystem::temp_directory_path() / "gothic-groom-test-XXXXXX").string();
    if(mkdtemp(pat.data()) == nullptr)
      throw std::runtime_error("mkdtemp failed");
    path = pat;
    }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    }
  };

void testHalfPacking() {
  require(HairAssetCpu::unpackHalf(HairAssetCpu::packHalf(0.f)) == 0.f, "fp16 zero");
  for(float v = -60.f; v <= 60.f; v += 0.37f) {
    const float u   = HairAssetCpu::unpackHalf(HairAssetCpu::packHalf(v));
    const float err = std::abs(u - v);
    // Max fp16 step at 60 cm is 0.03125 cm / 2 -> <= 0.0035 cm = 0.035 mm? Wait: at [32..64], ULP = 1/32 = 0.03125 cm, half ULP = 0.0156 cm.
    // Within head radius (<= 16 cm), ULP = 1/128 = 0.0078 cm = 0.078 mm (half ULP = 0.039 mm).
    const float limit = std::abs(v) <= 16.f ? 0.005f : 0.02f;
    require(err <= limit, "fp16 error too large at " + std::to_string(v));
    }
  const auto p2 = HairAssetCpu::unpackHalf2x16(HairAssetCpu::packHalf2x16(-12.345f, 0.008f));
  require(std::abs(p2.x - (-12.345f)) < 0.005f, "packHalf2x16 x");
  require(std::abs(p2.y - 0.008f) < 0.0002f, "packHalf2x16 y (hair half-width)");
  }

void testOct16Packing() {
  const Tempest::Vec3 dirs[] = {
    { 1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1},
    { 0.57735f,  0.57735f,  0.57735f}, {-0.57735f, -0.57735f, -0.57735f},
    { 0.3f,     -0.8f,      0.5196f},  {-0.7f,      0.2f,     -0.6856f},
    };
  for(const auto& d : dirs) {
    const float         len = d.length();
    const Tempest::Vec3 n   = d / len;
    const Tempest::Vec3 u   = HairAssetCpu::unpackOct16(HairAssetCpu::packOct16(n));
    const float         dot = std::clamp(Tempest::Vec3::dotProduct(n, u), -1.f, 1.f);
    require(std::acos(dot) < 0.02f, "oct16 angle error > 0.02 rad");
    }
  }

HairAssetCpu makeSyntheticAsset() {
  HairAssetCpu a;
  a.sourceVersion  = HairAssetCpu::Version2;
  a.materialName   = "OWN_HERO_HEAD_STRANDS.TGA";
  a.capMeshRelPath = "hero_cap.glb";
  a.bboxMin        = {-12.f, -15.f, -14.f};
  a.bboxMax        = { 12.f,  15.f,  14.f};
  a.bboxCenter     = {  0.f,   0.f,   0.f};
  a.bboxRadius     = 23.f;

  struct Spec { HairGroupKind kind; uint32_t k; uint32_t n; float w; float len; };
  const Spec specs[] = {
    {HairGroupKind::HairCrown, 16, 40, 0.016f, 14.0f},
    {HairGroupKind::HairShort,  6, 20, 0.014f,  3.5f},
    {HairGroupKind::Beard,      8, 24, 0.010f,  2.5f},
    {HairGroupKind::Stubble,    3, 16, 0.008f,  0.4f},
    };

  for(const auto& sp : specs) {
    HairGroupDesc g;
    g.kind            = sp.kind;
    g.attach          = HairAttachMode::Rigid;
    g.firstStrand     = uint32_t(a.strands.size());
    g.strandCount     = sp.n;
    g.firstPoint      = uint32_t(a.points.size());
    g.pointsPerStrand = sp.k;
    g.meanWidthCm     = sp.w;
    g.meanLengthCm    = sp.len;
    HairAssetCpu::defaultFadeRange(sp.kind, g.lodFadeStartM, g.lodFadeEndM);
    a.groups.push_back(g);

    for(uint32_t s = 0; s < sp.n; ++s) {
      HairStrandMetaGpu m;
      m.randId = uint8_t((s * 37u + uint32_t(sp.kind) * 19u) & 0xFFu);
      a.strands.push_back(m);
      for(uint32_t j = 0; j < sp.k; ++j) {
        const float t = float(j) / float(sp.k - 1u);
        HairPointGpu pt;
        pt.posXY   = HairAssetCpu::packHalf2x16(float(s) * 0.1f - 2.f, 10.f - t * sp.len);
        pt.posZW   = HairAssetCpu::packHalf2x16(5.f - t * 2.f, sp.w * 0.5f);
        pt.tanVis  = uint32_t(HairAssetCpu::packOct16({0.f, -1.f, 0.f})) | (200u << 16u) | (uint32_t(t * 255.f) << 24u);
        pt.nrmTint = uint32_t(HairAssetCpu::packOct16({0.f, 0.f, 1.f})) | (128u << 16u) | (uint32_t(sp.kind) << 24u);
        a.points.push_back(pt);
        }
      }
    }
  return a;
  }

void testGrm2RoundTrip(const TempDir& tmp) {
  const auto src  = makeSyntheticAsset();
  const auto file = tmp.path / "test.groom";
  HairAssetCpu::saveGrm2(file, src);

  const auto loaded = HairAssetCpu::load(file, 1.0f);
  require(loaded.sourceVersion == 2, "GRM2 version");
  require(loaded.materialName == src.materialName, "GRM2 material name");
  require(loaded.capMeshRelPath == src.capMeshRelPath, "GRM2 capMeshRelPath");
  require(loaded.groups.size() == 4, "GRM2 group count");
  require(loaded.points.size() == src.points.size(), "GRM2 point count");
  require(loaded.strands.size() == src.strands.size(), "GRM2 strand count");
  require(std::memcmp(loaded.points.data(), src.points.data(), src.points.size() * sizeof(HairPointGpu)) == 0,
          "GRM2 points exact round-trip");
  require(std::memcmp(loaded.strands.data(), src.strands.data(), src.strands.size() * sizeof(HairStrandMetaGpu)) == 0,
          "GRM2 strands exact round-trip");

  const auto half = HairAssetCpu::load(file, 0.5f);
  require(half.groups[0].strandCount == 20, "GRM2 share=0.5 strand count");
  require(std::abs(half.groups[0].meanWidthCm - src.groups[0].meanWidthCm * 2.f) < 1e-4f,
          "GRM2 share=0.5 widens surviving strands");
  }

void testGrm1Upgrade(const TempDir& tmp) {
  // Write a synthetic legacy GRM1 file with 2 groups (k=16 hair + k=3 stubble).
  const auto file = tmp.path / "legacy.groom";
  std::ofstream out(file, std::ios::binary);
  out.write("GRM1", 4);
  const uint32_t groups = 2;
  out.write(reinterpret_cast<const char*>(&groups), 4);
  char mat[64] = {};
  std::strncpy(mat, "OWN_HERO_HEAD_STRANDS.TGA", 63);
  out.write(mat, 64);

  struct G1Pt { float pos[3]; float tan[3]; float hw; uint32_t bits; };
  auto writeGroup = [&](uint32_t k, uint32_t n) {
    out.write(reinterpret_cast<const char*>(&k), 4);
    out.write(reinterpret_cast<const char*>(&n), 4);
    for(uint32_t s = 0; s < n; ++s) {
      for(uint32_t j = 0; j < k; ++j) {
        G1Pt p{};
        p.pos[0] = float(s);
        p.pos[1] = -float(j);
        p.pos[2] = 2.f;
        p.tan[1] = -1.f;
        p.hw     = 0.008f;
        p.bits   = uint32_t(HairAssetCpu::packOct16({0.f, 0.f, 1.f})) | (180u << 16u) | (100u << 24u);
        out.write(reinterpret_cast<const char*>(&p), sizeof(p));
        }
      }
    std::vector<uint8_t> ids((n + 3u) / 4u * 4u, 77u);
    out.write(reinterpret_cast<const char*>(ids.data()), std::streamsize(ids.size()));
    };
  writeGroup(16, 8);
  writeGroup(3, 6);
  out.close();

  const auto loaded = HairAssetCpu::load(file, 1.0f);
  require(loaded.sourceVersion == 1, "GRM1 version detected");
  require(loaded.groups.size() == 2, "GRM1 2 groups");
  require(loaded.groups[0].kind == HairGroupKind::HairCrown, "GRM1 k=16 inferred as HairCrown");
  require(loaded.groups[1].kind == HairGroupKind::Stubble, "GRM1 k=3 inferred as Stubble");
  require(loaded.points.size() == 8 * 16 + 6 * 3, "GRM1 point count");
  require(loaded.strands[0].randId == 77u, "GRM1 randId preserved");
  }

void testMemoryBudget() {
  // Reference hero head from cost.md: 58,898 strands, 747,000 points -> was 78 MB in GRM1.
  const size_t bytes = 747000u * sizeof(HairPointGpu) + 58898u * sizeof(HairStrandMetaGpu);
  require(bytes <= 13u * 1024u * 1024u, "GRM2 hero VRAM budget must be <= 13 MB (was 78 MB)");
  }

void testLod2DAndRoughness() {
  const auto asset = makeSyntheticAsset();
  HairLodParams vulkanP;
  vulkanP.targetMergePx = 0.5f;
  vulkanP.metalProfile  = false;

  // Approximate 1080p, 67.5 deg vFOV -> pixelAtHeadCm = 2 * distCm / (1.4966 * 1080)
  auto pxAt = [](float distM) { return 2.f * (distM * 100.f) / (1.4966f * 1080.f); };

  // Stubble fades out at 1.6 m.
  const auto stubNear = HairLod::evaluateGroup(asset.groups[3], 0.5f, 1.f, pxAt(0.5f), vulkanP);
  const auto stubFar  = HairLod::evaluateGroup(asset.groups[3], 1.7f, 1.f, pxAt(1.7f), vulkanP);
  require(stubNear.activeStrands > 0 && stubNear.shadowStrands == 0, "stubble visible near, never casts shadows");
  require(stubFar.activeStrands == 0, "stubble culled past 1.6 m");

  // Close-up portrait density floor (Phase H3.5): even on Metal profile at 0.4 m, crown & stubble keep dense fine strands.
  HairLodParams metalP;
  metalP.targetMergePx = 0.65f;
  metalP.metalProfile  = true;
  const auto metalCrown04 = HairLod::evaluateGroup(asset.groups[0], 0.4f, 1.f, pxAt(0.4f), metalP);
  const auto metalStub04  = HairLod::evaluateGroup(asset.groups[3], 0.4f, 1.f, pxAt(0.4f), metalP);
  const auto metalCrown25 = HairLod::evaluateGroup(asset.groups[0], 2.5f, 1.f, pxAt(2.5f), metalP);
  require(metalCrown04.activeStrands * 10u >= asset.groups[0].strandCount * 8u,
          "Metal close-up (0.4 m) preserves >= 80% crown strands without noodle fattening");
  require(metalStub04.activeStrands * 10u >= asset.groups[3].strandCount * 8u,
          "Metal close-up (0.4 m) preserves >= 80% stubble strands without sparse dots");
  require(metalCrown25.activeStrands * 4u <= asset.groups[0].strandCount,
          "Metal mid/far distance (2.5 m) still compresses crown strands >= 4x for crowd perf");

  // Beard visible at 1 m, culled past 4.5 m.
  const auto beardNear = HairLod::evaluateGroup(asset.groups[2], 1.0f, 1.f, pxAt(1.0f), vulkanP);
  const auto beardFar  = HairLod::evaluateGroup(asset.groups[2], 4.6f, 1.f, pxAt(4.6f), vulkanP);
  require(beardNear.activeStrands > 0, "beard visible at 1 m");
  require(beardFar.activeStrands == 0, "beard culled past 4.5 m");

  // HairCrown: stride progresses 1 -> 2 -> 4 while preserving exact tip index (k - 1).
  const auto hairClose = HairLod::evaluateGroup(asset.groups[0], 0.4f, 1.f, pxAt(0.4f), vulkanP);
  const auto hairMid   = HairLod::evaluateGroup(asset.groups[0], 2.5f, 1.f, pxAt(2.5f), vulkanP);
  const auto hairFar   = HairLod::evaluateGroup(asset.groups[0], 6.5f, 1.f, pxAt(6.5f), vulkanP);
  const auto hairFade  = HairLod::evaluateGroup(asset.groups[0], 9.5f, 1.f, pxAt(9.5f), vulkanP);
  const auto hairGone  = HairLod::evaluateGroup(asset.groups[0], 11.5f, 1.f, pxAt(11.5f), vulkanP);

  require(hairClose.stride == 1 && hairClose.effectivePoints == 16, "hair at 0.4 m uses full 16 points");
  require(hairMid.stride == 2 && hairMid.effectivePoints == 9, "hair at 2.5 m uses stride=2");
  require(hairFar.stride == 4 && hairFar.effectivePoints == 5, "hair at 6.5 m uses stride=4");
  for(const auto& l : {hairClose, hairMid, hairFar}) {
    const uint32_t lastIdx = std::min((l.effectivePoints - 1u) * l.stride, 15u);
    require(lastIdx == 15u, "segment LOD must preserve exact tip vertex k-1");
    }
  require(hairClose.shadowStrands > 0 && hairClose.shadowStride >= 2, "near hair casts sparse stride>=2 shadow");
  require(hairFade.activeStrands > 0 && hairFade.fadeAlpha > 0.4f && hairFade.fadeAlpha < 0.6f, "hair cross-fades at 9.5 m");
  require(hairFade.shadowStrands == 0, "hair stops casting strand shadows past 8 m (cap takes over)");
  require(hairGone.activeStrands == 0, "hair strands disabled past 11 m");

  // Cap Mesh cross-fade.
  require(HairLod::capAlpha(5.0f) == 0.f, "cap hidden near");
  require(std::abs(HairLod::capAlpha(9.5f) - 0.5f) < 1e-4f, "cap half-faded at 9.5 m");
  require(HairLod::capAlpha(12.0f) == 1.f, "cap full at 12 m");

  // ORM.a roughness encoding & legacy card compatibility.
  require(std::abs(HairLod::decodeOrmAlpha(1.0f) - HairLod::BaseRoughness) < 1e-5f,
          "legacy orm.a == 1.0 must decode to BaseRoughness (0.40)");
  const float r1 = HairLod::roughnessLod(1.f, 0.f);
  const float r4 = HairLod::roughnessLod(4.f, 0.f);
  const float rw = HairLod::roughnessLod(1.f, 1.f);
  require(r4 > r1 + 0.10f, "wider LOD ribbons must widen highlight roughness");
  require(rw < r1 - 0.10f, "wet hair must lower roughness");
  for(float r : {0.20f, 0.30f, 0.40f, 0.55f, 0.72f}) {
    const float enc = HairLod::encodeOrmAlpha(r);
    require(enc >= 0.55f && enc <= 0.99f, "encoded orm.a stays inside [0.55, 0.99] (> 0.5)");
    require(std::abs(HairLod::decodeOrmAlpha(enc) - r) < 0.002f, "orm.a roughness round-trip");
    }
  }

void testSkinAttachment(const TempDir& tmp) {
  // 1. Barycentric uint8 packing always keeps bu + bv <= 255.
  for(const auto& uv : std::vector<std::pair<float, float>>{{0.f, 0.f}, {1.f, 0.f}, {0.f, 1.f},
                                                            {0.5f, 0.5f}, {0.501f, 0.501f}, {0.3333f, 0.6667f}}) {
    uint8_t bu = 0, bv = 0;
    HairSkin::packBaryUV(uv.first, uv.second, bu, bv);
    require(uint32_t(bu) + uint32_t(bv) <= 255u, "packed baryU + baryV must never exceed 255");
    }

  // 2. Closest point on triangle across interior, edges, and vertices.
  const Tempest::Vec3 a(0.f, 0.f, 0.f), b(4.f, 0.f, 0.f), c(0.f, 4.f, 0.f);
  float w0 = 0.f, w1 = 0.f, w2 = 0.f;
  {
    const auto q = HairSkin::closestPointOnTriangle(Tempest::Vec3(1.f, 1.f, 2.f), a, b, c, w0, w1, w2);
    require((q - Tempest::Vec3(1.f, 1.f, 0.f)).length() < 1e-5f, "interior projection onto triangle plane");
    require(std::abs(w0 - 0.5f) < 1e-5f && std::abs(w1 - 0.25f) < 1e-5f && std::abs(w2 - 0.25f) < 1e-5f,
            "interior barycentrics exact");
  }
  {
    const auto q = HairSkin::closestPointOnTriangle(Tempest::Vec3(-2.f, -3.f, 1.f), a, b, c, w0, w1, w2);
    require((q - a).length() < 1e-5f && w0 == 1.f && w1 == 0.f && w2 == 0.f, "closest vertex A");
  }
  {
    const auto q = HairSkin::closestPointOnTriangle(Tempest::Vec3(3.f, 3.f, 0.f), a, b, c, w0, w1, w2);
    require((q - Tempest::Vec3(2.f, 2.f, 0.f)).length() < 1e-5f && std::abs(w1 - 0.5f) < 1e-5f && std::abs(w2 - 0.5f) < 1e-5f,
            "closest point on hypotenuse BC");
  }

  // 3. Identity at rest, pure translation, and 90-degree rotation of strand + tangent + normal.
  {
    const auto id = HairSkin::computeTriTransform(a, b, c, a, b, c);
    Tempest::Vec3 p(1.f, 1.f, 3.f), tan(0.f, 0.f, 1.f), nrm(1.f, 0.f, 0.f);
    const Tempest::Vec3 root(1.f, 1.f, 0.f);
    HairSkin::applyCpu(id, 64, 64, root, p, tan, nrm);
    require((p - Tempest::Vec3(1.f, 1.f, 3.f)).length() < 1e-5f, "rest skin transform must be bit-exact identity");
    require((tan - Tempest::Vec3(0.f, 0.f, 1.f)).length() < 1e-5f, "rest tangent unchanged");
  }
  {
    // Rotate triangle 90 deg around +Z and translate by (2, -5, 1).
    const Tempest::Vec3 shift(2.f, -5.f, 1.f);
    const Tempest::Vec3 a1 = Tempest::Vec3(0.f, 0.f, 0.f) + shift;
    const Tempest::Vec3 b1 = Tempest::Vec3(0.f, 4.f, 0.f) + shift;
    const Tempest::Vec3 c1 = Tempest::Vec3(-4.f, 0.f, 0.f) + shift;
    const auto tri = HairSkin::computeTriTransform(a, b, c, a1, b1, c1);
    const Tempest::Vec3 root(0.f, 0.f, 0.f);
    Tempest::Vec3 tip(3.f, 0.f, 0.f), tan(1.f, 0.f, 0.f), nrm(0.f, 0.f, 1.f);
    HairSkin::applyCpu(tri, 0, 0, root, tip, tan, nrm);
    // Root translates by shift, (3,0,0) offset rotates 90 deg around +Z -> (0,3,0).
    require((tip - (shift + Tempest::Vec3(0.f, 3.f, 0.f))).length() < 1e-4f, "90-deg skin rotation moves strand tip accurately");
    require((tan - Tempest::Vec3(0.f, 1.f, 0.f)).length() < 1e-4f, "90-deg skin rotation rotates tangent");
    require((nrm - Tempest::Vec3(0.f, 0.f, 1.f)).length() < 1e-4f, "90-deg skin rotation preserves normal");
  }
  {
    // Degenerate collapsed triangle must not produce NaN.
    const auto deg = HairSkin::computeTriTransform(a, b, c, a, a, a);
    require(std::isfinite(deg.dA_qx.w) && std::isfinite(deg.dB_qy.w) && std::isfinite(deg.dC_qz.w),
            "degenerate triangle produces finite identity quaternion");
  }

  // 4. bindToHeadMesh excludes eyes/teeth, compacts active triangles, leaves HairCrown Rigid, and GRM2 round-trips skinTris.
  GltfHeadMesh head;
  // Part 0 ("face"): vertices 0..3 form a 2-triangle chin quad on x=0, y in [-4..4], z in [-4..4].
  head.mesh.positions = {
    {0.f, -4.f, -4.f}, {0.f, 4.f, -4.f}, {0.f, 4.f, 4.f}, {0.f, -4.f, 4.f},
    // Part 1 ("left_eye"): vertices 4..6 placed right on top of the chin to prove part exclusion.
    {0.01f, -1.f, -1.f}, {0.01f, 1.f, -1.f}, {0.01f, 0.f, 1.f},
    };
  head.parts = {
    {"face",     0, 4},
    {"left_eye", 4, 3},
    };
  asset::SubMesh sub;
  for(uint16_t i = 0; i < 7; ++i)
    sub.wedges.push_back({{-1.f, 0.f, 0.f}, {0.f, 0.f}, i});
  sub.triangles = {{{0, 1, 2}}, {{0, 2, 3}}, {{4, 5, 6}}};
  head.mesh.sub_meshes.push_back(std::move(sub));

  HairAssetCpu cpu;
  cpu.sourceVersion = HairAssetCpu::Version2;
  cpu.materialName  = "TEST_SKIN.TGA";
  cpu.bboxMin       = Tempest::Vec3(-5.f, -10.f, -5.f);
  cpu.bboxMax       = Tempest::Vec3( 5.f,  15.f,  5.f);
  cpu.bboxCenter    = (cpu.bboxMin + cpu.bboxMax) * 0.5f;

  auto addGroup = [&](HairGroupKind kind, uint32_t k, const std::vector<Tempest::Vec3>& roots) {
    HairGroupDesc g;
    g.kind            = kind;
    g.attach          = HairAttachMode::Rigid;
    g.firstStrand     = uint32_t(cpu.strands.size());
    g.strandCount     = uint32_t(roots.size());
    g.firstPoint      = uint32_t(cpu.points.size());
    g.pointsPerStrand = k;
    g.meanWidthCm     = 0.04f;
    g.meanLengthCm    = 3.f;
    HairAssetCpu::defaultFadeRange(kind, g.lodFadeStartM, g.lodFadeEndM);
    cpu.groups.push_back(g);

    const uint16_t tanOct = HairAssetCpu::packOct16(Tempest::Vec3(-1.f, 0.f, 0.f));
    const uint16_t nrmOct = HairAssetCpu::packOct16(Tempest::Vec3(-1.f, 0.f, 0.f));
    for(size_t s = 0; s < roots.size(); ++s) {
      for(uint32_t j = 0; j < k; ++j) {
        const float         t  = float(j) / float(k - 1u);
        const Tempest::Vec3 lp = roots[s] + Tempest::Vec3(-2.5f * t, 0.f, 0.f) - cpu.bboxCenter;
        HairPointGpu        pt;
        pt.posXY   = HairAssetCpu::packHalf2x16(lp.x, lp.y);
        pt.posZW   = HairAssetCpu::packHalf2x16(lp.z, 0.02f);
        pt.tanVis  = uint32_t(tanOct) | (200u << 16u) | (uint32_t(t * 255.f) << 24u);
        pt.nrmTint = uint32_t(nrmOct) | (128u << 16u) | ((uint32_t(kind) & 0x0Fu) << 24u);
        cpu.points.push_back(pt);
        }
      HairStrandMetaGpu m;
      m.randId = uint8_t((s * 37u) & 0xFFu);
      cpu.strands.push_back(m);
      }
    };

  // Group 0: HairCrown (should remain Rigid)
  addGroup(HairGroupKind::HairCrown, 6, {Tempest::Vec3(0.f, 12.f, 0.f), Tempest::Vec3(0.f, 12.f, 1.f)});
  // Group 1: Beard (3 roots on chin + 1 far outlier at x=8 cm)
  addGroup(HairGroupKind::Beard, 4, {
    Tempest::Vec3(0.02f, 0.f, 0.f),
    Tempest::Vec3(0.0f,  2.f, -2.f),
    Tempest::Vec3(-0.1f, -2.f, 2.f),
    Tempest::Vec3(8.0f,  0.f, 0.f),
    });

  const uint32_t bound = HairSkin::bindToHeadMesh(cpu, head, 1.5f);
  require(bound == 3u, "3 of 4 beard strands bind to face, outlier stays unbound");
  require(cpu.groups[0].attach == HairAttachMode::Rigid, "HairCrown stays Rigid");
  require(cpu.groups[1].attach == HairAttachMode::SkinAttached, "Beard becomes SkinAttached");
  require(!cpu.skinTris.empty() && cpu.skinTris.size() <= 2u, "skinTris compacted to unique active face triangles");
  for(const auto& st : cpu.skinTris)
    require(st.v0 < 4u && st.v1 < 4u && st.v2 < 4u, "left_eye vertices must be excluded from skin attachment");
  for(uint32_t s = 0; s < 3u; ++s) {
    const auto& m = cpu.strands[cpu.groups[1].firstStrand + s];
    require(m.guide0 < cpu.skinTris.size(), "bound beard strand points to valid active skin triangle");
    require(uint32_t(m.guideWeight) + uint32_t(m.baryV) <= 255u, "bound strand baryUV sum <= 255");
    }
  require(cpu.strands[cpu.groups[1].firstStrand + 3u].guide0 == HairAssetCpu::UnboundSkinTri,
          "far outlier strand marked UnboundSkinTri");

  // Save and reload GRM2 (full and share=0.5) and verify skinTris persistence.
  const auto grmPath = tmp.path / "skin_attached.groom";
  HairAssetCpu::saveGrm2(grmPath, cpu);
  const HairAssetCpu loaded = HairAssetCpu::load(grmPath, 1.f);
  require(loaded.skinTris.size() == cpu.skinTris.size(), "GRM2 round-trip preserves skinTris count");
  require(loaded.groups[1].attach == HairAttachMode::SkinAttached, "GRM2 round-trip preserves SkinAttached mode");
  for(size_t i = 0; i < cpu.skinTris.size(); ++i)
    require(loaded.skinTris[i].v0 == cpu.skinTris[i].v0 &&
            loaded.skinTris[i].v1 == cpu.skinTris[i].v1 &&
            loaded.skinTris[i].v2 == cpu.skinTris[i].v2, "skinTris vertex indices match after round-trip");

  const HairAssetCpu half = HairAssetCpu::load(grmPath, 0.5f);
  require(half.skinTris.size() == cpu.skinTris.size(), "share<1 load keeps full skinTris table valid");
  for(uint32_t s = 0; s < half.groups[1].strandCount; ++s) {
    const uint16_t ti = half.strands[half.groups[1].firstStrand + s].guide0;
    require(ti == HairAssetCpu::UnboundSkinTri || ti < half.skinTris.size(), "share<1 strand triIdx valid");
    }

  // Evaluate FaceRig displacement through HairSkin::evaluate.
  std::vector<Tempest::Vec3> restPos, currPos;
  for(const auto& p : head.mesh.positions) {
    restPos.emplace_back(p.x, p.y, p.z);
    currPos.emplace_back(p.x, p.y - 3.f, p.z);
    }
  std::vector<HairSkinTriGpu> gpuTris;
  require(HairSkin::evaluate(loaded.skinTris, restPos, currPos, gpuTris) == loaded.skinTris.size(),
          "HairSkin::evaluate outputs one GPU record per active skin triangle");
  require(std::abs(gpuTris[0].dA_qx.y + 3.f) < 1e-4f, "evaluated delta matches -3 cm jaw drop");
  }

void testGuidePhysicsCpu(const TempDir& tmp) {
  // 1. Guide generation + GRM2 round-trip for HairDynamic long loose hair.
  HairAssetCpu cpu;
  cpu.sourceVersion = HairAssetCpu::Version2;
  cpu.materialName  = "TEST_PHYS.TGA";
  cpu.bboxMin       = Tempest::Vec3(-15.f, -35.f, -15.f);
  cpu.bboxMax       = Tempest::Vec3( 15.f,  15.f,  15.f);
  cpu.bboxCenter    = (cpu.bboxMin + cpu.bboxMax) * 0.5f;

  constexpr uint32_t Strands = 120;
  constexpr uint32_t K       = 16;
  HairGroupDesc g;
  g.kind            = HairGroupKind::HairDynamic;
  g.attach          = HairAttachMode::Rigid;
  g.firstStrand     = 0;
  g.strandCount     = Strands;
  g.firstPoint      = 0;
  g.pointsPerStrand = K;
  g.meanWidthCm     = 0.04f;
  g.meanLengthCm    = 30.f;
  HairAssetCpu::defaultFadeRange(g.kind, g.lodFadeStartM, g.lodFadeEndM);
  cpu.groups.push_back(g);

  const uint16_t tanOct = HairAssetCpu::packOct16(Tempest::Vec3(0.f, -1.f, 0.f));
  const uint16_t nrmOct = HairAssetCpu::packOct16(Tempest::Vec3(0.f, 0.f, 1.f));
  for(uint32_t s = 0; s < Strands; ++s) {
    const float ang = float(s) * 6.283185f / float(Strands);
    const float rx  = std::cos(ang) * 9.f;
    const float rz  = std::sin(ang) * 9.f;
    for(uint32_t j = 0; j < K; ++j) {
      const float         t  = float(j) / float(K - 1u);
      const Tempest::Vec3 lp = Tempest::Vec3(rx, 8.f - 30.f * t, rz) - cpu.bboxCenter;
      HairPointGpu        pt;
      pt.posXY   = HairAssetCpu::packHalf2x16(lp.x, lp.y);
      pt.posZW   = HairAssetCpu::packHalf2x16(lp.z, 0.02f);
      pt.tanVis  = uint32_t(tanOct) | (210u << 16u) | (uint32_t(t * 255.f) << 24u);
      pt.nrmTint = uint32_t(nrmOct) | (128u << 16u) | ((uint32_t(g.kind) & 0x0Fu) << 24u);
      cpu.points.push_back(pt);
      }
    HairStrandMetaGpu m;
    m.randId = uint8_t((s * 29u) & 0xFFu);
    cpu.strands.push_back(m);
    }

  const uint32_t nGuides = HairPhysics::generateGuides(cpu, 24u, 0.08f);
  require(nGuides == 24u, "generateGuides creates requested 24 guide strands");
  require(cpu.groups[0].attach == HairAttachMode::GuideSimulated, "HairDynamic becomes GuideSimulated");
  require(cpu.guidePoints.size() == size_t(24u * K), "guidePoints stores all 24*16 rest points");
  require(cpu.guidePoints[0].stiffness == 1.f && cpu.guidePoints[K - 1].stiffness < 0.10f,
          "guide stiffness is 1.0 at root and decays cleanly toward tip");
  for(uint32_t s = 0; s < Strands; ++s) {
    require(cpu.strands[s].guide0 < nGuides && cpu.strands[s].guide1 < nGuides, "render strand bound to valid guides");
    require(cpu.strands[s].guideWeight <= 128u, "secondary guide weight <= 0.5");
    }

  // Round-trip save/load GRM2 with guides.
  const auto grmPath = tmp.path / "guided.groom";
  HairAssetCpu::saveGrm2(grmPath, cpu);
  const HairAssetCpu loaded = HairAssetCpu::load(grmPath, 1.f);
  require(loaded.hasGuides() && loaded.guides.size() == 24u && loaded.guidePoints.size() == size_t(24u * K),
          "GRM2 round-trip preserves guide descriptors and rest points");
  require(loaded.groups[0].attach == HairAttachMode::GuideSimulated, "GRM2 round-trip preserves GuideSimulated mode");

  // 2. 6 analytical BoneRole capsules on a humanoid SkeletonProfile.
  const std::vector<std::string> boneNames = {
    "BIP01", "BIP01 PELVIS", "BIP01 SPINE1", "BIP01 SPINE2", "BIP01 NECK", "BIP01 HEAD",
    "BIP01 L CLAVICLE", "BIP01 L UPPERARM", "BIP01 R CLAVICLE", "BIP01 R UPPERARM"
    };
  const SkeletonProfile prof = SkeletonProfile::detect(boneNames);
  const std::vector<Tempest::Vec3> bonePos = {
    {0, 0, 0}, {0, 95, 0}, {0, 118, 0}, {0, 138, 0}, {0, 152, 0}, {0, 165, 0},
    {-8, 146, 0}, {-20, 142, 0}, {8, 146, 0}, {20, 142, 0}
    };
  auto boneMat = [&](size_t id) {
    auto m = Tempest::Matrix4x4::mkIdentity();
    if(id < bonePos.size())
      m.translate(bonePos[id]);
    return m;
    };
  HairCapsuleGpu capsBase[HairSimParamsGpu::MaxCapsules];
  const uint32_t nCapsBase = HairPhysics::buildCapsules(prof, boneMat, boneMat(5), Tempest::Vec3(0.f, 2.f, 0.f), 0.f, 0.f, capsBase);
  HairCapsuleGpu caps[HairSimParamsGpu::MaxCapsules];
  const uint32_t nCaps = HairPhysics::buildCapsules(prof, boneMat, boneMat(5), Tempest::Vec3(0.f, 2.f, 0.f), 1.5f, 1.f, caps);
  require(nCapsBase == 6u && nCaps == 6u, "buildCapsules generates all 6 humanoid capsules (Head, Neck, Chest, L/R Shoulder, Collar)");
  require(caps[2].aRadius.w >= capsBase[2].aRadius.w + 1.4f, "chest capsule incorporates collarPadCm");

  // 3. Tiering, dt clamp, inertia clamp, teleport reset, and Tier 2 wake reset.
  require(HairPhysics::evaluateTier(2.f) == HairPhysics::Tier0 && HairPhysics::substepsForTier(0) == 4u, "Tier 0 < 6 m");
  require(HairPhysics::evaluateTier(10.f) == HairPhysics::Tier1 && HairPhysics::substepsForTier(1) == 2u, "Tier 1 6..15 m");
  require(HairPhysics::evaluateTier(20.f) == HairPhysics::Tier2 && HairPhysics::substepsForTier(2) == 0u, "Tier 2 > 15 m");

  HairMotionState ms;
  HairSimParamsGpu sp;
  uint32_t tier = 99;
  const auto m0 = Tempest::Matrix4x4::mkIdentity();
  require(HairPhysics::buildFrameParams(ms, m0, 0.2f, 2.f, 0.f, Tempest::Vec3(0, 0, 5), 24, 24 * K, caps, nCaps, false, sp, tier),
          "first Tier 0 frame schedules compute dispatch");
  require((sp.flags & HairSimParamsGpu::FlagReset) != 0u, "first frame sets RESET flag");
  require(sp.gravityAndDt.w <= HairPhysics::MaxFrameDtSec / 4.f + 1e-6f, "dt=0.2s clamped to MaxFrameDtSec");
  require(sp.windAndTime.z > 400.f, "5 m/s world wind converts to positive +Z local drag acceleration");

  // Teleport 10 m -> RESET flag.
  auto mJump = Tempest::Matrix4x4::mkIdentity();
  mJump.translate(Tempest::Vec3(1000.f, 0.f, 0.f));
  require(HairPhysics::buildFrameParams(ms, mJump, 1.f / 60.f, 2.f, 0.f, Tempest::Vec3(0), 24, 24 * K, caps, nCaps, false, sp, tier),
          "teleport frame dispatches reset");
  require((sp.flags & HairSimParamsGpu::FlagReset) != 0u, "10 m teleport triggers RESET");

  // Tier 2 -> sleep (returns false), then wake -> RESET.
  require(!HairPhysics::buildFrameParams(ms, mJump, 1.f / 60.f, 20.f, 0.f, Tempest::Vec3(0), 24, 24 * K, caps, nCaps, false, sp, tier),
          "Tier 2 (>15 m) skips simulation (0 ms GPU)");
  require(tier == HairPhysics::Tier2, "reported tier is Tier 2");
  require(HairPhysics::buildFrameParams(ms, mJump, 1.f / 60.f, 2.f, 0.f, Tempest::Vec3(0), 24, 24 * K, caps, nCaps, false, sp, tier),
          "returning from Tier 2 wakes simulation");
  require((sp.flags & HairSimParamsGpu::FlagReset) != 0u, "wake from Tier 2 triggers RESET");
  }

void testWetnessAndAntiAliasing() {
  // 1. Dry weather: zero shelter queries, zero wetness.
  HairWetness::State st;
  Wetness::State     dryWet;
  const Tempest::Vec3 headA(0.f, 160.f, 0.f);
  require(!HairWetness::needsShelterQuery(st, dryWet, false, headA),
          "dry weather must not trigger overhead shelter raycasts");
  require(HairWetness::step(st, 1.f, dryWet, false, 0.f, 0.5f) == 0.f,
          "dry weather keeps hair completely dry");

  // 2. Active rain under open sky: soaks monotonically and caches shelter queries.
  const Wetness::State heavyRain = Wetness::makeInstant(1.f);
  require(HairWetness::needsShelterQuery(st, heavyRain, false, headA),
          "rain triggers initial shelter query");
  HairWetness::recordShelter(st, 1.f, headA);
  require(!HairWetness::needsShelterQuery(st, heavyRain, false, headA),
          "fresh shelter sample is cached within 0.25 s and 25 cm");
  require(HairWetness::needsShelterQuery(st, heavyRain, false, headA + Tempest::Vec3(30.f, 0.f, 0.f)),
          "moving > 25 cm invalidates shelter cache");

  float prevW = 0.f;
  for(int i = 0; i < 20; ++i) {
    const float w = HairWetness::step(st, 1.f, heavyRain, false, 0.f, 0.f);
    require(w >= prevW, "open-sky rain wetness increases monotonically");
    prevW = w;
    }
  require(st.wetness > 0.90f, "20 s of full open-sky downpour saturates hair > 0.90");

  // 3. Stepping under a roof (exposure=0) during heavy rain dries hair gradually (or keeps it dry instantly).
  HairWetness::recordShelter(st, 0.f, headA);
  const float beforeRoof = st.wetness;
  for(int i = 0; i < 15; ++i)
    HairWetness::step(st, 1.f, heavyRain, false, 0.f, 0.f);
  require(st.wetness < beforeRoof - 0.10f, "stepping under roof during rain dries hair");

  HairWetness::State stInst;
  HairWetness::recordShelter(stInst, 0.f, headA);
  require(HairWetness::step(stInst, 0.f, heavyRain, true, 0.f, 0.f) == 0.f,
          "instant bench rain under roof keeps hair strictly dry");
  HairWetness::recordShelter(stInst, 1.f, headA);
  require(HairWetness::step(stInst, 0.f, heavyRain, true, 0.f, 0.f) > 0.95f,
          "instant bench rain under open sky saturates hair immediately");

  // 4. Water immersion (diving/swimming) soaks rapidly even in dry weather under a roof,
  //    and dries faster in direct open sunlight than in shade/indoors.
  HairWetness::State stWater;
  HairWetness::recordShelter(stWater, 0.f, headA);
  HairWetness::step(stWater, 0.5f, dryWet, false, 1.f, 0.f);
  require(stWater.wetness >= 0.999f, "diving saturates hair to 1.0 within 0.5 s");

  HairWetness::State stSun = stWater;
  HairWetness::recordShelter(stSun, 1.f, headA);
  HairWetness::State stShade = stWater;
  HairWetness::recordShelter(stShade, 0.f, headA);
  for(int i = 0; i < 20; ++i) {
    HairWetness::step(stSun,   1.f, dryWet, false, 0.f, 0.6f);
    HairWetness::step(stShade, 1.f, dryWet, false, 0.f, 0.6f);
    }
  require(stSun.wetness < stShade.wetness - 0.10f, "direct open sunlight dries hair faster than roof shade");

  // 5. Phase H3 roughness/wetHint & 3 m strandId AA filter invariants.
  require(HairLod::wetHintFromRoughness(HairLod::BaseRoughness) == 0.f,
          "dry BaseRoughness (0.40) has strictly 0 wetHint");
  require(HairLod::wetHintFromRoughness(HairLod::WetRoughness) > 0.99f,
          "wet roughness (0.22) produces full wetHint=1.0");
  require(std::abs(HairLod::roughnessLod(1.5f, 0.f) - HairLod::BaseRoughness) < 1e-5f,
          "close-up aliasRatio <= 1.5 preserves crisp BaseRoughness");
  require(HairLod::roughnessLod(12.f, 0.f) > 0.65f,
          "3 m sub-pixel aliasRatio=12 widens dry roughness smoothly");
  const float idNearLo = HairLod::strandIdFilter(0.0f, 1.5f);
  const float idNearHi = HairLod::strandIdFilter(1.0f, 1.5f);
  const float idFarLo  = HairLod::strandIdFilter(0.0f, 12.0f);
  const float idFarHi  = HairLod::strandIdFilter(1.0f, 12.0f);
  require(idNearLo == 0.f && idNearHi == 1.f, "close-up preserves full strandId glint variety");
  require((idFarHi - idFarLo) < 0.20f, "3 m AA filter compresses strandId shift variance to prevent braid moire");
  }

void testHelmetHairDetection() {
  // 1. Bare body / non-helmet armor neck ring (local X along head bone <= 12 cm): must NOT hide hair.
  const Tempest::Vec3 bareNeck[] = {
    { 3.5f,  2.0f,  5.0f},
    { 6.4f, -1.5f, -4.5f},
    {11.4f,  0.0f,  0.0f}, // MPFB upper neck max
    };
  require(!HairHelmet::pointsCoverHead(bareNeck, 3),
          "bare body and MPFB neck vertices (<= 11.4 cm) must not trigger helmet hiding");

  // 2. Boundary check around HeadCrownThresholdCm (26.5 cm): keeps open-nape tricorn hat (25.8 cm)
  //    with hair intact while hiding scalp/ponytail under all full helmets & hoods (>= 27.2 cm).
  const Tempest::Vec3 pirateHat[]      = {{4.0f, 0.f, 0.f}, {25.8f, 1.f, 0.f}};
  const Tempest::Vec3 atThreshold[]    = {{26.5f, 0.f, 0.f}};
  const Tempest::Vec3 paladinMidHelm[] = {{5.0f, 0.f, 0.f}, {27.2f, 0.f, 1.f}};
  const Tempest::Vec3 paladinHelm[]    = {{5.0f, 0.f, 0.f}, {31.8f, 0.f, 2.f}};
  require(!HairHelmet::pointsCoverHead(pirateHat,      2), "open pirate tricorn hat (25.8 cm) keeps hair visible");
  require( HairHelmet::pointsCoverHead(atThreshold,    1), "point at 26.5 cm covers head");
  require( HairHelmet::pointsCoverHead(paladinMidHelm, 2), "paladin mail coif (27.2 cm) hides hair");
  require( HairHelmet::pointsCoverHead(paladinHelm,    2), "paladin helmet crown (31.8 cm) hides hair");
  require(!HairHelmet::pointsCoverHead(nullptr,        0), "empty point list does not cover head");

  // 3. Env switch OPENGOTHIC_HELMET_HIDE_HAIR=0 disables hiding; default is enabled.
  unsetenv("OPENGOTHIC_HELMET_HIDE_HAIR");
  require(HairHelmet::enabled(), "helmet hair hiding is enabled by default");
  setenv("OPENGOTHIC_HELMET_HIDE_HAIR", "0", 1);
  require(!HairHelmet::enabled(), "OPENGOTHIC_HELMET_HIDE_HAIR=0 disables helmet hair hiding");
  setenv("OPENGOTHIC_HELMET_HIDE_HAIR", "1", 1);
  require(HairHelmet::enabled(), "OPENGOTHIC_HELMET_HIDE_HAIR=1 enables helmet hair hiding");
  unsetenv("OPENGOTHIC_HELMET_HIDE_HAIR");
  }

} // namespace

int main() {
  try {
    TempDir tmp;
    testHalfPacking();
    testOct16Packing();
    testGrm2RoundTrip(tmp);
    testGrm1Upgrade(tmp);
    testMemoryBudget();
    testLod2DAndRoughness();
    testSkinAttachment(tmp);
    testGuidePhysicsCpu(tmp);
    testWetnessAndAntiAliasing();
    testHelmetHairDetection();
    std::cout << "{\"test\":\"groom\",\"passed\":true,\"assertions\":" << checks << "}\n";
    return 0;
    }
  catch(const std::exception& err) {
    std::cerr << "groom test failed: " << err.what() << '\n';
    return 1;
    }
  }
