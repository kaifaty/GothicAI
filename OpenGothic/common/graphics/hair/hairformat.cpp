#include "hairformat.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace {

template<class T>
void readExact(std::ifstream& in, T* dst, size_t count) {
  if(count == 0)
    return;
  in.read(reinterpret_cast<char*>(dst), std::streamsize(sizeof(T) * count));
  if(!in)
    throw std::runtime_error("unexpected end of groom file");
  }

template<class T>
void writeExact(std::ofstream& out, const T* src, size_t count) {
  if(count == 0)
    return;
  out.write(reinterpret_cast<const char*>(src), std::streamsize(sizeof(T) * count));
  if(!out)
    throw std::runtime_error("failed writing groom file");
  }

struct Grm1Point {
  float    pos[3];
  float    tan[3];
  float    halfWidth;
  uint32_t bits; // octX | octY<<8 | vis<<16 | tint<<24
  };
static_assert(sizeof(Grm1Point) == 32, "GRM1 point is 32 bytes");

struct Grm2Header {
  char     magic[4];
  uint32_t version;
  uint32_t flags;
  uint32_t groupCount;
  uint32_t guideCount;      // reserved for Phase H2 (0 in H0)
  uint32_t skinAttachCount; // reserved for Phase H1 (0 in H0)
  float    bboxMin[3];
  float    bboxMax[3];
  char     materialName[64];
  char     capPath[128];
  };
static_assert(sizeof(Grm2Header) == 240, "GRM2 header size check");

struct Grm2GroupDisk {
  uint8_t  kind;
  uint8_t  attach;
  uint16_t pointsPerStrand;
  uint32_t strandCount;
  float    meanWidthCm;
  float    meanLengthCm;
  float    lodFadeStartM;
  float    lodFadeEndM;
  };
static_assert(sizeof(Grm2GroupDisk) == 24, "GRM2 group header size check");

HairGroupKind inferGrm1Kind(uint32_t k, uint32_t groupIndex) {
  if(k <= 3)
    return HairGroupKind::Stubble;
  if(k == 8)
    return HairGroupKind::Beard;
  if(k <= 6)
    return HairGroupKind::HairShort;
  return groupIndex == 0 ? HairGroupKind::HairCrown : HairGroupKind::HairDynamic;
  }

std::string readCString(const char* buf, size_t maxLen) {
  size_t len = 0;
  while(len < maxLen && buf[len] != '\0')
    ++len;
  return std::string(buf, len);
  }

void updateBounds(HairAssetCpu& asset) {
  asset.bboxCenter = (asset.bboxMin + asset.bboxMax) * 0.5f;
  const Tempest::Vec3 half = (asset.bboxMax - asset.bboxMin) * 0.5f;
  asset.bboxRadius = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);
  }

} // namespace

uint16_t HairAssetCpu::packHalf(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  const uint32_t sign = (bits >> 16u) & 0x8000u;
  int32_t        exp  = int32_t((bits >> 23u) & 0xFFu) - 127 + 15;
  uint32_t       mant = bits & 0x007FFFFFu;

  if(exp <= 0) {
    if(exp < -10)
      return uint16_t(sign);
    mant = (mant | 0x00800000u) >> uint32_t(1 - exp);
    if((mant & 0x00001000u) != 0u)
      mant += 0x00002000u;
    return uint16_t(sign | (mant >> 13u));
    }
  if(exp >= 31)
    return uint16_t(sign | 0x7BFFu); // clamp finite values to max half (65504)
  if((mant & 0x00001000u) != 0u) {
    mant += 0x00002000u;
    if((mant & 0x00800000u) != 0u) {
      mant = 0;
      ++exp;
      if(exp >= 31)
        return uint16_t(sign | 0x7BFFu);
      }
    }
  return uint16_t(sign | (uint32_t(exp) << 10u) | (mant >> 13u));
  }

float HairAssetCpu::unpackHalf(uint16_t h) {
  const uint32_t sign = (uint32_t(h) & 0x8000u) << 16u;
  uint32_t       exp  = (uint32_t(h) >> 10u) & 0x1Fu;
  uint32_t       mant = uint32_t(h) & 0x03FFu;
  uint32_t       bits = 0;

  if(exp == 0) {
    if(mant == 0) {
      bits = sign;
      } else {
      exp = 1;
      while((mant & 0x0400u) == 0u) {
        mant <<= 1u;
        --exp;
        }
      mant &= 0x03FFu;
      bits = sign | ((exp + 127u - 15u) << 23u) | (mant << 13u);
      }
    } else if(exp == 31u) {
    bits = sign | 0x7F800000u | (mant << 13u);
    } else {
    bits = sign | ((exp + 127u - 15u) << 23u) | (mant << 13u);
    }

  float out = 0.f;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
  }

uint32_t HairAssetCpu::packHalf2x16(float x, float y) {
  return uint32_t(packHalf(x)) | (uint32_t(packHalf(y)) << 16u);
  }

Tempest::Vec2 HairAssetCpu::unpackHalf2x16(uint32_t bits) {
  return Tempest::Vec2(unpackHalf(uint16_t(bits & 0xFFFFu)),
                       unpackHalf(uint16_t(bits >> 16u)));
  }

uint16_t HairAssetCpu::packOct16(const Tempest::Vec3& dir) {
  const float l1 = std::abs(dir.x) + std::abs(dir.y) + std::abs(dir.z);
  float       x  = l1 > 1e-12f ? dir.x / l1 : 0.f;
  float       y  = l1 > 1e-12f ? dir.y / l1 : 0.f;
  const float z  = l1 > 1e-12f ? dir.z / l1 : 1.f;
  if(z < 0.f) {
    const float ox = (1.f - std::abs(y)) * (x >= 0.f ? 1.f : -1.f);
    const float oy = (1.f - std::abs(x)) * (y >= 0.f ? 1.f : -1.f);
    x = ox;
    y = oy;
    }
  const uint32_t ex = uint32_t(std::clamp(std::lround((x * 0.5f + 0.5f) * 255.f), 0l, 255l));
  const uint32_t ey = uint32_t(std::clamp(std::lround((y * 0.5f + 0.5f) * 255.f), 0l, 255l));
  return uint16_t(ex | (ey << 8u));
  }

Tempest::Vec3 HairAssetCpu::unpackOct16(uint16_t bits) {
  float x = (float(bits & 0xFFu) / 255.f) * 2.f - 1.f;
  float y = (float((bits >> 8u) & 0xFFu) / 255.f) * 2.f - 1.f;
  float z = 1.f - std::abs(x) - std::abs(y);
  if(z < 0.f) {
    const float ox = (1.f - std::abs(y)) * (x >= 0.f ? 1.f : -1.f);
    const float oy = (1.f - std::abs(x)) * (y >= 0.f ? 1.f : -1.f);
    x = ox;
    y = oy;
    }
  const float len = std::sqrt(x * x + y * y + z * z);
  if(len <= 1e-12f)
    return Tempest::Vec3(0, 1, 0);
  return Tempest::Vec3(x / len, y / len, z / len);
  }

void HairAssetCpu::defaultFadeRange(HairGroupKind kind, float& startM, float& endM) {
  switch(kind) {
    case HairGroupKind::Stubble:
      startM = 1.2f;
      endM   = 1.6f;
      break;
    case HairGroupKind::Beard:
      startM = 3.2f;
      endM   = 4.5f;
      break;
    case HairGroupKind::Brows:
      startM = 2.5f;
      endM   = 3.5f;
      break;
    case HairGroupKind::HairShort:
      startM = 6.5f;
      endM   = 9.5f;
      break;
    case HairGroupKind::HairCrown:
    case HairGroupKind::HairDynamic:
    case HairGroupKind::Count:
    default:
      startM = 8.0f;
      endM   = 11.0f;
      break;
    }
  }

HairAssetCpu HairAssetCpu::load(const std::filesystem::path& path, float share) {
  std::ifstream in(path, std::ios::binary);
  if(!in)
    throw std::runtime_error("unable to open groom file: " + path.string());

  char magic[4] = {};
  readExact(in, magic, 4);
  share = std::clamp(share, 0.01f, 1.f);

  HairAssetCpu asset;

  if(std::memcmp(magic, "GRM2", 4) == 0) {
    in.seekg(0, std::ios::beg);
    Grm2Header hdr{};
    readExact(in, &hdr, 1);
    if(hdr.version != Version2)
      throw std::runtime_error("unsupported GRM2 version");
    if(hdr.groupCount == 0 || hdr.groupCount > MaxGroups)
      throw std::runtime_error("invalid GRM2 group count");
    if(hdr.skinAttachCount > MaxSkinTris)
      throw std::runtime_error("invalid GRM2 skin attach triangle count");
    if(hdr.guideCount > MaxGuides)
      throw std::runtime_error("invalid GRM2 guide strand count");

    asset.sourceVersion  = Version2;
    asset.materialName   = readCString(hdr.materialName, sizeof(hdr.materialName));
    asset.capMeshRelPath = readCString(hdr.capPath, sizeof(hdr.capPath));
    asset.bboxMin        = Tempest::Vec3(hdr.bboxMin[0], hdr.bboxMin[1], hdr.bboxMin[2]);
    asset.bboxMax        = Tempest::Vec3(hdr.bboxMax[0], hdr.bboxMax[1], hdr.bboxMax[2]);
    updateBounds(asset);

    std::vector<Grm2GroupDisk> diskGroups(hdr.groupCount);
    readExact(in, diskGroups.data(), diskGroups.size());

    size_t totalPoints  = 0;
    size_t totalStrands = 0;
    asset.groups.resize(hdr.groupCount);
    for(uint32_t g = 0; g < hdr.groupCount; ++g) {
      const auto& dg = diskGroups[g];
      if(dg.pointsPerStrand < 2 || dg.pointsPerStrand > MaxPointsPerSt || dg.strandCount == 0 || dg.strandCount > MaxStrands)
        throw std::runtime_error("invalid GRM2 group parameters");
      auto& grp = asset.groups[g];
      grp.kind            = dg.kind < uint8_t(HairGroupKind::Count) ? HairGroupKind(dg.kind) : HairGroupKind::HairCrown;
      grp.attach          = dg.attach <= uint8_t(HairAttachMode::GuideSimulated) ? HairAttachMode(dg.attach) : HairAttachMode::Rigid;
      grp.pointsPerStrand = dg.pointsPerStrand;
      grp.strandCount     = std::max<uint32_t>(1, uint32_t(std::ceil(float(dg.strandCount) * share)));
      grp.firstStrand     = uint32_t(totalStrands);
      grp.firstPoint      = uint32_t(totalPoints);
      grp.meanWidthCm     = std::max(dg.meanWidthCm, 1e-4f) * (float(dg.strandCount) / float(grp.strandCount));
      grp.meanLengthCm    = std::max(dg.meanLengthCm, 0.1f);
      grp.lodFadeStartM   = dg.lodFadeStartM;
      grp.lodFadeEndM     = std::max(dg.lodFadeEndM, dg.lodFadeStartM + 0.1f);
      totalStrands += grp.strandCount;
      totalPoints  += size_t(grp.strandCount) * grp.pointsPerStrand;
      }

    asset.points.resize(totalPoints);
    asset.strands.resize(totalStrands);
    for(uint32_t g = 0; g < hdr.groupCount; ++g) {
      const auto&  dg       = diskGroups[g];
      const auto&  grp      = asset.groups[g];
      const float  wider    = float(dg.strandCount) / float(grp.strandCount);
      const size_t k        = grp.pointsPerStrand;
      const size_t keptPts  = size_t(grp.strandCount) * k;
      const size_t fullPts  = size_t(dg.strandCount) * k;

      readExact(in, asset.points.data() + grp.firstPoint, keptPts);
      if(fullPts > keptPts)
        in.seekg(std::streamoff((fullPts - keptPts) * sizeof(HairPointGpu)), std::ios::cur);

      if(wider > 1.0001f) {
        for(size_t i = 0; i < keptPts; ++i) {
          auto&        pt = asset.points[grp.firstPoint + i];
          const auto   zw = unpackHalf2x16(pt.posZW);
          pt.posZW        = packHalf2x16(zw.x, zw.y * wider);
          }
        }

      readExact(in, asset.strands.data() + grp.firstStrand, grp.strandCount);
      if(dg.strandCount > grp.strandCount)
        in.seekg(std::streamoff((dg.strandCount - grp.strandCount) * sizeof(HairStrandMetaGpu)), std::ios::cur);
      }

    if(hdr.skinAttachCount > 0) {
      asset.skinTris.resize(hdr.skinAttachCount);
      readExact(in, asset.skinTris.data(), asset.skinTris.size());
      }

    if(hdr.guideCount > 0) {
      asset.guides.resize(hdr.guideCount);
      readExact(in, asset.guides.data(), asset.guides.size());
      size_t totalGuidePts = 0;
      for(const auto& gd : asset.guides) {
        if(gd.pointCount < 2 || gd.pointCount > MaxGuidePoints)
          throw std::runtime_error("invalid GRM2 guide point count");
        if(gd.firstPoint != totalGuidePts)
          throw std::runtime_error("non-contiguous GRM2 guide point layout");
        totalGuidePts += gd.pointCount;
        }
      asset.guidePoints.resize(totalGuidePts);
      readExact(in, asset.guidePoints.data(), asset.guidePoints.size());
      }

    return asset;
    }

  if(std::memcmp(magic, "GRM1", 4) != 0)
    throw std::runtime_error("not a GRM1 or GRM2 groom file");

  // Transparent upgrade of legacy GRM1 into compact GRM2 GPU representation.
  uint32_t groupCount = 0;
  char     matBuf[64] = {};
  readExact(in, &groupCount, 1);
  readExact(in, matBuf, 64);
  if(groupCount == 0 || groupCount > MaxGroups)
    throw std::runtime_error("invalid GRM1 group count");

  asset.sourceVersion = 1;
  asset.materialName  = readCString(matBuf, sizeof(matBuf));
  asset.bboxMin       = Tempest::Vec3( 1e9f,  1e9f,  1e9f);
  asset.bboxMax       = Tempest::Vec3(-1e9f, -1e9f, -1e9f);

  struct RawGroup {
    uint32_t               k       = 0;
    uint32_t               kept    = 0;
    float                  wider   = 1.f;
    std::vector<Grm1Point> pts;
    std::vector<uint8_t>   ids;
    };
  std::vector<RawGroup> raw(groupCount);
  size_t totalPoints  = 0;
  size_t totalStrands = 0;

  for(uint32_t g = 0; g < groupCount; ++g) {
    auto&    rg      = raw[g];
    uint32_t strands = 0;
    readExact(in, &rg.k, 1);
    readExact(in, &strands, 1);
    if(rg.k < 2 || rg.k > MaxPointsPerSt || strands == 0 || strands > MaxStrands)
      throw std::runtime_error("invalid GRM1 group parameters");

    rg.kept  = std::max<uint32_t>(1, uint32_t(std::ceil(float(strands) * share)));
    rg.wider = float(strands) / float(rg.kept);
    rg.pts.resize(size_t(rg.k) * strands);
    rg.ids.resize((size_t(strands) + 3u) / 4u * 4u);
    readExact(in, rg.pts.data(), rg.pts.size());
    readExact(in, rg.ids.data(), rg.ids.size());

    const size_t keptPts = size_t(rg.kept) * rg.k;
    for(size_t i = 0; i < keptPts; ++i) {
      const auto& p = rg.pts[i].pos;
      asset.bboxMin.x = std::min(asset.bboxMin.x, p[0]);
      asset.bboxMin.y = std::min(asset.bboxMin.y, p[1]);
      asset.bboxMin.z = std::min(asset.bboxMin.z, p[2]);
      asset.bboxMax.x = std::max(asset.bboxMax.x, p[0]);
      asset.bboxMax.y = std::max(asset.bboxMax.y, p[1]);
      asset.bboxMax.z = std::max(asset.bboxMax.z, p[2]);
      }
    totalStrands += rg.kept;
    totalPoints  += keptPts;
    }

  updateBounds(asset);
  asset.groups.resize(groupCount);
  asset.points.resize(totalPoints);
  asset.strands.resize(totalStrands);

  size_t curStrand = 0;
  size_t curPoint  = 0;
  for(uint32_t g = 0; g < groupCount; ++g) {
    const auto& rg  = raw[g];
    auto&       grp = asset.groups[g];
    grp.kind            = inferGrm1Kind(rg.k, g);
    grp.attach          = HairAttachMode::Rigid;
    grp.firstStrand     = uint32_t(curStrand);
    grp.strandCount     = rg.kept;
    grp.firstPoint      = uint32_t(curPoint);
    grp.pointsPerStrand = rg.k;
    defaultFadeRange(grp.kind, grp.lodFadeStartM, grp.lodFadeEndM);

    double widthSum  = 0.0;
    double lengthSum = 0.0;
    for(uint32_t s = 0; s < rg.kept; ++s) {
      const Grm1Point* src = rg.pts.data() + size_t(s) * rg.k;
      double           len = 0.0;
      for(uint32_t j = 0; j < rg.k; ++j) {
        const float px = src[j].pos[0] - asset.bboxCenter.x;
        const float py = src[j].pos[1] - asset.bboxCenter.y;
        const float pz = src[j].pos[2] - asset.bboxCenter.z;
        const float hw = std::max(src[j].halfWidth * rg.wider, 1e-4f);
        widthSum += double(2.f * hw);
        if(j > 0) {
          const float dx = src[j].pos[0] - src[j - 1].pos[0];
          const float dy = src[j].pos[1] - src[j - 1].pos[1];
          const float dz = src[j].pos[2] - src[j - 1].pos[2];
          len += std::sqrt(double(dx) * dx + double(dy) * dy + double(dz) * dz);
          }

        const uint16_t tanOct = packOct16(Tempest::Vec3(src[j].tan[0], src[j].tan[1], src[j].tan[2]));
        const uint32_t vis8   = (src[j].bits >> 16u) & 0xFFu;
        const uint32_t tip8   = uint32_t(std::lround((float(j) / float(rg.k - 1u)) * 255.f));
        const uint32_t nrmOct = src[j].bits & 0xFFFFu;
        const uint32_t tint8  = (src[j].bits >> 24u) & 0xFFu;
        const uint32_t flags8 = uint32_t(grp.kind) & 0x0Fu;

        auto& dst   = asset.points[curPoint + size_t(s) * rg.k + j];
        dst.posXY   = packHalf2x16(px, py);
        dst.posZW   = packHalf2x16(pz, hw);
        dst.tanVis  = uint32_t(tanOct) | (vis8 << 16u) | (tip8 << 24u);
        dst.nrmTint = nrmOct | (tint8 << 16u) | (flags8 << 24u);
        }
      lengthSum += len;

      auto& meta       = asset.strands[curStrand + s];
      meta.guide0      = 0;
      meta.guide1      = 0;
      meta.guideWeight = 0;
      meta.randId      = rg.ids[s];
      meta.baryV       = 0;
      meta.clumpRadius = 0;
      }

    grp.meanWidthCm  = rg.kept > 0 ? float(widthSum / double(size_t(rg.kept) * rg.k)) : 0.015f;
    grp.meanLengthCm = rg.kept > 0 ? std::max(float(lengthSum / double(rg.kept)), 0.1f) : 1.f;

    curStrand += rg.kept;
    curPoint  += size_t(rg.kept) * rg.k;
    }

  return asset;
  }

void HairAssetCpu::saveGrm2(const std::filesystem::path& path, const HairAssetCpu& asset) {
  if(asset.groups.empty() || asset.groups.size() > MaxGroups)
    throw std::runtime_error("GRM2 requires 1..16 groups");
  if(asset.skinTris.size() > MaxSkinTris)
    throw std::runtime_error("GRM2 skin triangle count exceeds uint16 index limit");
  if(asset.guides.size() > MaxGuides)
    throw std::runtime_error("GRM2 guide strand count exceeds limit");

  std::ofstream out(path, std::ios::binary);
  if(!out)
    throw std::runtime_error("unable to create GRM2 file: " + path.string());

  Grm2Header hdr{};
  std::memcpy(hdr.magic, "GRM2", 4);
  hdr.version         = Version2;
  hdr.flags           = (asset.skinTris.empty() ? 0u : 1u) | (asset.guides.empty() ? 0u : 2u);
  hdr.groupCount      = uint32_t(asset.groups.size());
  hdr.guideCount      = uint32_t(asset.guides.size());
  hdr.skinAttachCount = uint32_t(asset.skinTris.size());
  hdr.bboxMin[0]      = asset.bboxMin.x;
  hdr.bboxMin[1]      = asset.bboxMin.y;
  hdr.bboxMin[2]      = asset.bboxMin.z;
  hdr.bboxMax[0]      = asset.bboxMax.x;
  hdr.bboxMax[1]      = asset.bboxMax.y;
  hdr.bboxMax[2]      = asset.bboxMax.z;
  std::strncpy(hdr.materialName, asset.materialName.c_str(), sizeof(hdr.materialName) - 1);
  std::strncpy(hdr.capPath, asset.capMeshRelPath.c_str(), sizeof(hdr.capPath) - 1);
  writeExact(out, &hdr, 1);

  std::vector<Grm2GroupDisk> diskGroups(asset.groups.size());
  for(size_t g = 0; g < asset.groups.size(); ++g) {
    const auto& src = asset.groups[g];
    auto&       dst = diskGroups[g];
    dst.kind            = uint8_t(src.kind);
    dst.attach          = uint8_t(src.attach);
    dst.pointsPerStrand = uint16_t(src.pointsPerStrand);
    dst.strandCount     = src.strandCount;
    dst.meanWidthCm     = src.meanWidthCm;
    dst.meanLengthCm    = src.meanLengthCm;
    dst.lodFadeStartM   = src.lodFadeStartM;
    dst.lodFadeEndM     = src.lodFadeEndM;
    }
  writeExact(out, diskGroups.data(), diskGroups.size());

  for(const auto& grp : asset.groups) {
    const size_t ptCount = size_t(grp.strandCount) * grp.pointsPerStrand;
    if(grp.firstPoint + ptCount > asset.points.size() || grp.firstStrand + grp.strandCount > asset.strands.size())
      throw std::runtime_error("GRM2 group slice out of bounds");
    writeExact(out, asset.points.data() + grp.firstPoint, ptCount);
    writeExact(out, asset.strands.data() + grp.firstStrand, grp.strandCount);
    }

  if(!asset.skinTris.empty())
    writeExact(out, asset.skinTris.data(), asset.skinTris.size());
  if(!asset.guides.empty()) {
    size_t expectedPts = 0;
    for(const auto& gd : asset.guides) {
      if(gd.pointCount < 2 || gd.pointCount > MaxGuidePoints || gd.firstPoint != expectedPts)
        throw std::runtime_error("invalid GRM2 guide descriptor layout");
      expectedPts += gd.pointCount;
      }
    if(expectedPts != asset.guidePoints.size())
      throw std::runtime_error("GRM2 guide point buffer size mismatch");
    writeExact(out, asset.guides.data(), asset.guides.size());
    writeExact(out, asset.guidePoints.data(), asset.guidePoints.size());
    }
  }
