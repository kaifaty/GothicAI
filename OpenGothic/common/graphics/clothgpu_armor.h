#pragma once

#include <cmath>
#include <cstddef>
#include <string_view>

#include "graphics/clothgpu.h"

// Declarative mapping from Gothic armor visual/instance tags to live ClothGpu capes.
// Pure platform header (zero RPG/Gothic VM dependencies) so gothic-clothgpu-test can verify it directly.
namespace ClothGpuCfg {

inline void basisFromYaw(float yawRad, Tempest::Vec3& outFwd, Tempest::Vec3& outRight) {
  // Matches Npc::mkPositionMatrix(): rotateOY(90 - degrees) maps local +Z to (cos(yaw), 0, sin(yaw)).
  outFwd   = {std::cos(yawRad), 0.f, std::sin(yawRad)};
  outRight = {std::sin(yawRad), 0.f, -std::cos(yawRad)};
  }

inline bool matchArmorCape(std::string_view rawTag, ClothDesc& out) {
  if(rawTag.empty())
    return false;

  char   buf[128];
  size_t len = 0u;
  for(const char ch : rawTag) {
    if(len + 1u >= sizeof(buf))
      break;
    buf[len++] = (ch >= 'a' && ch <= 'z') ? char(ch - 'a' + 'A') : ch;
    }
  buf[len] = '\0';
  const std::string_view tag(buf, len);

  const auto has = [&](std::string_view tok) {
    return tag.find(tok) != std::string_view::npos;
    };

  // Explicit exclusions: commoners, novices, convicts, bandits, women's dresses, light militia/merc.
  if(has("BAU") || has("NOV") || has("BDT") || has("PRISONER") || has("BABE") ||
     has("VLK_L") || has("VLK_M") || has("MIL_L") || has("SLD_L") || has("SLD_M") ||
     has("LEATHER") || has("PIR_") || has("PIRATE"))
    return false;

  // Paladins (Knight, Heavy Paladin, Paladin Skeleton): royal crimson & gold HeroCape
  if(has("PAL_H") || has("PAL_M") || has("PAL_SKELETON") || has("PALADIN")) {
    out           = presetDesc(Preset::HeroCape);
    out.widthTop  = 44.f;
    out.widthBot  = 74.f;
    out.height    = 108.f;
    out.colorMain = {0.42f, 0.08f, 0.08f, 0.78f};
    out.colorTrim = {0.76f, 0.58f, 0.22f, 0.0f};
    return true;
    }

  // Fire Mages (KDF): flowing scarlet & gold SilkCape
  if(has("KDF_H") || has("KDF_L") || has("KDFH") || has("KDFL") || has("ARMOR_KDF")) {
    out           = presetDesc(Preset::SilkCape);
    out.widthTop  = 42.f;
    out.widthBot  = 76.f;
    out.height    = 114.f;
    out.colorMain = {0.50f, 0.09f, 0.06f, 0.68f};
    out.colorTrim = {0.82f, 0.62f, 0.20f, 0.0f};
    return true;
    }

  // Water Mages (KDW): deep sapphire & silver SilkCape
  if(has("KDW_H") || has("KDW_L") || has("KDWH") || has("KDWL") || has("ARMOR_KDW")) {
    out           = presetDesc(Preset::SilkCape);
    out.widthTop  = 42.f;
    out.widthBot  = 76.f;
    out.height    = 114.f;
    out.colorMain = {0.10f, 0.20f, 0.42f, 0.62f};
    out.colorTrim = {0.72f, 0.76f, 0.82f, 0.0f};
    return true;
    }

  // Xardas / Seekers (Dementors): dark obsidian & crimson-trim HeavyCape
  if(has("XARDAS") || has("DEMENTOR") || has("ARMOR_DMN")) {
    out           = presetDesc(Preset::HeavyCape);
    out.widthTop  = 44.f;
    out.widthBot  = 78.f;
    out.height    = 116.f;
    out.colorMain = {0.09f, 0.08f, 0.10f, 0.88f};
    out.colorTrim = {0.34f, 0.12f, 0.12f, 0.0f};
    return true;
    }

  // Militia Officer / Heavy Guard (MIL_M): deep crimson half-cape
  if(has("MIL_M")) {
    out           = presetDesc(Preset::HeroCape);
    out.widthTop  = 42.f;
    out.widthBot  = 66.f;
    out.height    = 96.f;
    out.colorMain = {0.36f, 0.10f, 0.09f, 0.84f};
    out.colorTrim = {0.54f, 0.48f, 0.36f, 0.0f};
    return true;
    }

  // Dragon Hunters (DJG_H / DJG_M): heavy slate-leather travel cloak
  if(has("DJG_H") || has("DJG_M")) {
    out           = presetDesc(Preset::HeavyCape);
    out.widthTop  = 44.f;
    out.widthBot  = 70.f;
    out.height    = 104.f;
    out.colorMain = {0.18f, 0.16f, 0.15f, 0.88f};
    out.colorTrim = {0.42f, 0.28f, 0.18f, 0.0f};
    return true;
    }

  // Ring of Water Rangers: forest-teal travel cloak
  if(has("RANGER")) {
    out           = presetDesc(Preset::HeavyCape);
    out.widthTop  = 42.f;
    out.widthBot  = 70.f;
    out.height    = 106.f;
    out.colorMain = {0.12f, 0.24f, 0.22f, 0.85f};
    out.colorTrim = {0.48f, 0.44f, 0.32f, 0.0f};
    return true;
    }

  // Governor / Judge / High Noble / Ore Baron: royal burgundy & gold SilkCape
  if(has("GOVERNOR") || has("JUDGE") || has("VLK_H") || has("GOMEZ") || has("BARON")) {
    out           = presetDesc(Preset::SilkCape);
    out.widthTop  = 42.f;
    out.widthBot  = 72.f;
    out.height    = 108.f;
    out.colorMain = {0.28f, 0.10f, 0.20f, 0.70f};
    out.colorTrim = {0.74f, 0.58f, 0.24f, 0.0f};
    return true;
    }

  // Heavy Mercenary (SLD_H): weathered navy-steel shoulder cloak
  if(has("SLD_H")) {
    out           = presetDesc(Preset::HeavyCape);
    out.widthTop  = 42.f;
    out.widthBot  = 66.f;
    out.height    = 98.f;
    out.colorMain = {0.14f, 0.20f, 0.28f, 0.86f};
    out.colorTrim = {0.44f, 0.38f, 0.30f, 0.0f};
    return true;
    }

  return false;
  }

} // namespace ClothGpuCfg
