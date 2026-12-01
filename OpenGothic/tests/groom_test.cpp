// Pure CPU contract for GRM2/GRM1 hair format, fp16/oct16 packing, memory budget, and 2D-LOD
// (Phase H0: reports/render-features/2026-12-01-hair-next-gen/README.md).

#include "graphics/hair/hairformat.h"
#include "graphics/hair/hairlod.h"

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
    std::cout << "{\"test\":\"groom\",\"passed\":true,\"assertions\":" << checks << "}\n";
    return 0;
    }
  catch(const std::exception& err) {
    std::cerr << "groom test failed: " << err.what() << '\n';
    return 1;
    }
  }
