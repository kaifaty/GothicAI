#pragma once

// Unit tests for Charlie fabric sheen (BK2_SHEEN / GBufClothBits) and tiled detail_normal (BK2_DETAIL_NORMAL)
// materials.json parsing, conflict checks, G-buffer hint bit isolation, and Charlie BRDF math.

#include <cmath>
#include <cstdint>

namespace {

void clothDetailMaths() {
  constexpr uint8_t GBufCrownBit   = 1u << 0;
  constexpr uint8_t GBufFlatBit    = 1u << 1;
  constexpr uint8_t GBufAtstBit    = 1u << 2;
  constexpr uint8_t GBufWaterBit   = 1u << 3;
  constexpr uint8_t GBufHairBit    = 1u << 4;
  constexpr uint8_t GBufEyeBit     = 1u << 5;
  constexpr uint8_t GBufSkinBits   = GBufHairBit | GBufEyeBit;
  constexpr uint8_t GBufFoliageBit = 1u << 6;
  constexpr uint8_t GBufWindowBit  = 1u << 7;
  constexpr uint8_t GBufGrassBits  = GBufFoliageBit | GBufWindowBit;
  constexpr uint8_t GBufClothMask  = GBufCrownBit | GBufFoliageBit | GBufWindowBit;
  constexpr uint8_t GBufClothBits  = GBufCrownBit | GBufWindowBit;

  auto isWindow  = [&](uint8_t x) { return (x & GBufClothMask)==GBufWindowBit; };
  auto isFoliage = [&](uint8_t x) { return (x & GBufFoliageBit)!=0u; };
  auto isGrass   = [&](uint8_t x) { return (x & GBufGrassBits)==GBufGrassBits; };
  auto isCrown   = [&](uint8_t x) { return (x & GBufCrownBit)!=0u && (x & GBufGrassBits)!=GBufWindowBit; };
  auto isCloth   = [&](uint8_t x) { return (x & GBufClothMask)==GBufClothBits; };
  auto isHair    = [&](uint8_t x) { return (x & GBufSkinBits)==GBufHairBit; };
  auto isEye     = [&](uint8_t x) { return (x & GBufSkinBits)==GBufEyeBit; };
  auto isSkin    = [&](uint8_t x) { return (x & GBufSkinBits)==GBufSkinBits; };

  // Exhaustive isolation check across all lower flag combinations (flat/atst/water)
  for(uint8_t low : {uint8_t(0), GBufFlatBit, GBufAtstBit, uint8_t(GBufFlatBit|GBufAtstBit)}) {
    const uint8_t cloth = uint8_t(GBufClothBits | low);
    require(isCloth(cloth) && !isCrown(cloth) && !isWindow(cloth) && !isFoliage(cloth) && !isGrass(cloth) &&
            !isHair(cloth) && !isEye(cloth) && !isSkin(cloth),
            "GBufClothBits must be disjoint from crown, window, foliage, grass, hair, eye, and skin");

    const uint8_t win = uint8_t(GBufWindowBit | low);
    require(isWindow(win) && !isCloth(win) && !isCrown(win) && !isGrass(win),
            "GBufWindowBit alone must remain a window and never match cloth");

    const uint8_t crown = uint8_t(GBufCrownBit | low);
    const uint8_t crownLeaf = uint8_t(GBufCrownBit | GBufFoliageBit | low);
    require(isCrown(crown) && !isCloth(crown) && !isWindow(crown) &&
            isCrown(crownLeaf) && isFoliage(crownLeaf) && !isCloth(crownLeaf) && !isWindow(crownLeaf),
            "GBufCrownBit (alone or with foliage) must remain a crown and never match cloth");

    const uint8_t grass = uint8_t(GBufGrassBits | low);
    require(isGrass(grass) && isFoliage(grass) && !isWindow(grass) && !isCloth(grass),
            "GBufGrassBits must remain grass and never match cloth or window");
    }
  (void)GBufWaterBit;

  // 8-bit UNORM round-trip for clothEncodeSheen / clothDecodeSheen
  auto encodeSheen = [](float s) {
    const float c = std::clamp(s, 0.f, 1.f);
    return 0.55f + (0.99f - 0.55f) * c;
    };
  auto decodeSheen = [](float a) {
    if(a>=0.995f)
      return 0.5f;
    return std::clamp((a - 0.55f)/(0.99f - 0.55f), 0.f, 1.f);
    };
  for(float s : {0.0f, 0.15f, 0.35f, 0.50f, 0.75f, 1.0f}) {
    const float enc  = encodeSheen(s);
    const float q    = std::round(enc * 255.f) / 255.f;
    const float dec  = decodeSheen(q);
    require(q > 0.5f && q < 0.995f, "encoded sheen must stay strictly inside own-material UNORM range (0.5..0.995)");
    require(std::abs(dec - s) < 0.015f, "encoded/decoded sheen must round-trip within 8-bit UNORM tolerance");
    }

  // Charlie NDF must rise toward grazing angles (noH -> 0) and remain finite at normal incidence (noH = 1)
  auto charlieD = [](float r, float noH) {
    const float alpha = std::max(r*r, 0.07f);
    const float invR  = 1.f / alpha;
    const float sin2h = std::max(1.f - noH*noH, 0.0078125f);
    return (2.f + invR) * std::pow(sin2h, invR * 0.5f) / (2.f * 3.14159265f);
    };
  const float dHeadOn  = charlieD(0.85f, 1.0f);
  const float dMid     = charlieD(0.85f, 0.7f);
  const float dGrazing = charlieD(0.85f, 0.1f);
  require(std::isfinite(dHeadOn) && std::isfinite(dGrazing) && dGrazing > dMid && dMid > dHeadOn,
          "Charlie NDF must be finite and monotonically increase toward grazing angles");
  }

void clothDetailRecords(Tempest::Device& device, const Fixture& fixture) {
  clothDetailMaths();
  textFile(fixture.root/"materials/materials.json", R"({
    "CLOTH_GOOD.TGA": {
      "albedo": "solid.dds",
      "normal": "alpha.dds",
      "orm": "alpha.dds",
      "sheen": 0.45,
      "two_sided": "flip",
      "detail_normal": { "texture": "alpha.dds", "scale": 12.0, "strength": 0.6 }
    },
    "CLOTH_DEFAULTS.TGA": {
      "albedo": "solid.dds",
      "detail_normal": { "texture": "alpha.dds" },
      "sheen": 0.0
    },
    "SKIN_WITH_DETAIL.TGA": {
      "albedo": "solid.dds",
      "normal": "alpha.dds",
      "orm": "alpha.dds",
      "skin": true,
      "detail_normal": { "texture": "alpha.dds", "scale": 16.0, "strength": 0.35 }
    },
    "BAD_SHEEN_RANGE.TGA": {
      "albedo": "solid.dds",
      "sheen": 1.25
    },
    "BAD_SHEEN_SKIN.TGA": {
      "albedo": "solid.dds",
      "skin": true,
      "sheen": 0.4
    },
    "BAD_DETAIL_SCALE.TGA": {
      "albedo": "solid.dds",
      "detail_normal": { "texture": "alpha.dds", "scale": 0.0 }
    },
    "BAD_DETAIL_STRENGTH.TGA": {
      "albedo": "solid.dds",
      "detail_normal": { "texture": "alpha.dds", "strength": 2.5 }
    },
    "BAD_DETAIL_MISSING_TEX.TGA": {
      "albedo": "solid.dds",
      "detail_normal": { "scale": 8.0, "strength": 0.5 }
    },
    "BAD_DETAIL_PROJ.TGA": {
      "albedo": "solid.dds",
      "projection": { "tile_m": 2.0 },
      "detail_normal": { "texture": "alpha.dds", "scale": 8.0, "strength": 0.5 }
    }
  })");

  Resources resources(device);
  const auto good = Resources::loadMaterialMaps("CLOTH_GOOD.TGA");
  require(good.present && std::abs(good.sheen - 0.45f) < 1e-4f &&
          good.twoSided==Material::TwoSided::Flip &&
          good.detailNormal.present() &&
          std::abs(good.detailNormal.scale - 12.f) < 1e-4f &&
          std::abs(good.detailNormal.strength - 0.6f) < 1e-4f,
          "valid cloth sheen + detail_normal + two_sided record must parse cleanly");

  const auto defs = Resources::loadMaterialMaps("CLOTH_DEFAULTS.TGA");
  require(defs.present && defs.sheen==0.f && defs.detailNormal.present() &&
          std::abs(defs.detailNormal.scale - 8.f) < 1e-4f &&
          std::abs(defs.detailNormal.strength - 0.5f) < 1e-4f,
          "detail_normal defaults (scale=8, strength=0.5) and sheen=0 must parse cleanly");

  const auto skinDn = Resources::loadMaterialMaps("SKIN_WITH_DETAIL.TGA");
  require(skinDn.present && skinDn.skin && skinDn.detailNormal.present() &&
          std::abs(skinDn.detailNormal.scale - 16.f) < 1e-4f,
          "detail_normal must be allowed together with skin=true");

  for(const char* bad : {"BAD_SHEEN_RANGE.TGA", "BAD_SHEEN_SKIN.TGA",
                         "BAD_DETAIL_SCALE.TGA", "BAD_DETAIL_STRENGTH.TGA",
                         "BAD_DETAIL_MISSING_TEX.TGA", "BAD_DETAIL_PROJ.TGA"}) {
    require(!Resources::loadMaterialMaps(bad).present,
            "invalid sheen / detail_normal record must be rejected");
    }

  asset::Material src;
  src.texture = "CLOTH_GOOD.TGA";
  const Material mat(src, true);
  require(mat.hasDetailNormal() && std::abs(mat.sheen - 0.45f) < 1e-4f &&
          mat.twoSided==Material::TwoSided::Flip,
          "Material must propagate detailNormal, sheen, and twoSided from materials.json");

  Material other = mat;
  other.sheen = 0.2f;
  require(!(mat==other), "Material::operator== must distinguish different sheen values");
  other = mat;
  other.detailNormal.strength = 0.2f;
  require(!(mat==other), "Material::operator== must distinguish different detail_normal parameters");
  }

} // namespace
