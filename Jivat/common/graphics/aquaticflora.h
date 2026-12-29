#pragma once

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <string_view>

// Automatic modern aquatic & lakeside flora upgrade (reports/render-features/2026-12-04-grass-auto-v2/README.md):
// upgrades 2002 low-res pond duckweed mats (NW_MISC_DUCKWEED_01), water lily pads (NW_MISC_SEEROSE_01),
// water lily blossoms (NW_MISC_SEEROSE_BLUETE_*), and shoreline reeds/water-grass (NW_MISC_GRASS_SPITZEN_01,
// OW_LOB_BUSH_REED_V1_*, OW_LOB_BUSH_WATER_V1_*) with water-wave buoyancy, waterfall plunge agitation,
// hero wading parting, crisp procedural micro-detail/venation, anti-halo alpha refinement, wet PBR roughness
// and backlit translucency — with 0 B binary assets in git.
//
// Packed in Bucket::extraFlags bits 1..3 (BK2_AQUATIC_MASK = 0xEu, BK2_AQUATIC_SHIFT = 1u).
// Gated by VF2_AQUATIC_FLORA = 0x400 in SceneDesc::viewFlags2.
//
// Switches:
//   [INTERNAL] aquaticFlora=1 (default)
//   JIVAT_AQUATIC_FLORA=0|1|off|on
//   bench `aquatic on|off|default`
namespace AquaticFlora {

enum class Class : uint8_t {
  None       = 0,
  Duckweed   = 1, // floating duckweed mats (NW_MISC_DUCKWEED_01, NW_NATURE_DUCKWEED_*)
  LilyPad    = 2, // floating water lily pads (NW_MISC_SEEROSE_01)
  LilyFlower = 3, // floating water lily blossoms (NW_MISC_SEEROSE_BLUETE_WEISS/ROT_01/02)
  WaterReed  = 4, // shoreline reeds & water-grass (NW_MISC_GRASS_SPITZEN_01, OW_LOB_BUSH_REED_V1_*, OW_LOB_BUSH_WATER_V1_*)
  WaterGrass = 5, // grass of the bed baked into the world mesh (NW_NATURE_GRASS_DECAL_01): only bends with the stream
  };

constexpr uint32_t ExtraFlagShift = 1u;
constexpr uint32_t ExtraFlagMask  = 0x7u << ExtraFlagShift; // 0xEu in Bucket::extraFlags

inline constexpr uint32_t packExtraFlags(Class cls) {
  return (uint32_t(cls) & 0x7u) << ExtraFlagShift;
  }

inline constexpr Class unpackClass(uint32_t extraFlags) {
  const uint32_t v = (extraFlags >> ExtraFlagShift) & 0x7u;
  return v <= uint32_t(Class::WaterGrass) ? static_cast<Class>(v) : Class::None;
  }

namespace detail {

inline std::string toUpperStem(std::string_view raw) {
  const auto slash = raw.find_last_of("/\\");
  if(slash != std::string_view::npos)
    raw.remove_prefix(slash + 1);
  const auto dot = raw.find_last_of('.');
  if(dot != std::string_view::npos)
    raw = raw.substr(0, dot);
  std::string out;
  out.reserve(raw.size());
  for(char c : raw)
    out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  // Strip Gothic room prefix `S:<ROOM>_` if present
  if(out.size() > 2 && out[0] == 'S' && out[1] == ':') {
    const auto us = out.find('_', 2);
    if(us != std::string::npos && us + 1 < out.size())
      out = out.substr(us + 1);
    }
  return out;
  }

inline bool hasAny(std::string_view s, std::initializer_list<std::string_view> tokens) {
  for(auto tok : tokens)
    if(s.find(tok) != std::string_view::npos)
      return true;
  return false;
  }

inline Class classifyOne(std::string_view raw) {
  const std::string s = toUpperStem(raw);
  if(s.empty())
    return Class::None;

  // Hard exclusions: dry architecture, water surfaces, waterfalls, terrain ground, inventory items, NPCs.
  if(hasAny(s, {
      "WATERFALL", "WFALL", "SWAMPWATER", "SEA_01", "LAKE01_WATERFALL",
      "HOUSEGRASS", "CITY", "HARBOUR", "MONASTERY", "WALL", "ROOF",
      "FLOOR", "BODEN", "GROUND", "PATH", "STEIN", "STONE", "ROCK",
      "BARK", "TRUNK", "WOOD", "ITFO_", "ITMI_", "ITRU_", "ITSC_", "ITAR_", "HUM_"
      }))
    return Class::None;

  if(hasAny(s, {"DUCKWEED"}))
    return Class::Duckweed;

  if(hasAny(s, {"SEEROSE_BLUETE", "WATERLILI_RED", "WATERLILI_WHITE", "WATERLILY_FLOWER", "LOTUS"}))
    return Class::LilyFlower;

  if(hasAny(s, {"SEEROSE", "WATERLILI", "WATERLILY", "LILYPAD"}))
    return Class::LilyPad;

  if(hasAny(s, {"GRASS_SPITZEN", "BUSH_REED", "BUSH_WATER", "WATERGRASS", "CATTAIL", "SCHILF", "MOWOREED"}))
    return Class::WaterReed;

  return Class::None;
  }

} // namespace detail

inline Class classify(std::string_view matName, std::string_view texName) {
  if(const Class c = detail::classifyOne(texName); c != Class::None)
    return c;
  return detail::classifyOne(matName);
  }

// The world mesh has this grass by the water; the same texture on objects is dry grass and stays an ordinary material.
inline Class classifyWorldMesh(std::string_view matName, std::string_view texName) {
  if(const Class c = classify(matName, texName); c != Class::None)
    return c;
  return detail::toUpperStem(texName) == "NW_NATURE_GRASS_DECAL_01" ? Class::WaterGrass : Class::None;
  }

struct SwitchState final {
  bool ini = true;
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline std::atomic<int>& benchState() {
  static std::atomic<int> v{-1}; // -1 = default/ini/env, 0 = off, 1 = on
  return v;
  }

inline bool parseBool(std::string_view raw, bool& out) {
  std::string s;
  s.reserve(raw.size());
  for(char c : raw) {
    if(!std::isspace(static_cast<unsigned char>(c)))
      s.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    }
  if(s=="0" || s=="off" || s=="false" || s=="no") {
    out = false;
    return true;
    }
  if(s=="1" || s=="on" || s=="true" || s=="yes") {
    out = true;
    return true;
    }
  return false;
  }

inline bool envSwitch(bool& out) {
  const char* e = std::getenv("JIVAT_AQUATIC_FLORA");
  if(e == nullptr || e[0] == '\0')
    return false;
  return parseBool(e, out);
  }

inline void setSwitch(bool ini) {
  SwitchState s;
  s.ini = ini;
  envSwitch(s.ini);
  switchState() = s;
  }

inline void setBenchSwitch(int v) {
  benchState().store(v < 0 ? -1 : (v != 0 ? 1 : 0), std::memory_order_relaxed);
  }

inline bool enabled() {
  const int ov = benchState().load(std::memory_order_relaxed);
  if(ov >= 0)
    return ov != 0;
  static const bool once = [] {
    bool envVal = switchState().ini;
    if(envSwitch(envVal))
      switchState().ini = envVal;
    return true;
    }();
  (void)once;
  return switchState().ini;
  }

} // namespace AquaticFlora
