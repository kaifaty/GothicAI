#pragma once

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#include "graphics/foliagewind.h"

// Automatic world-wide living foliage classifier (wind + backlit sun translucency SSS) for original & HD Gothic
// trees, conifers, bushes, ferns, reeds, hanging plants, ivy and forest canopies without needing per-texture
// materials.json entries (reports/render-features/2026-12-03-foliage-auto/README.md).
//
// Switches:
//   [INTERNAL] foliageAuto=1 (default)
//   OPENGOTHIC_FOLIAGE_AUTO=0|1|off|on
//   bench `foliage auto on|off|default`
namespace FoliageAuto {

enum class Class : uint8_t {
  None     = 0, // bark, wood, ground terrain, architecture, stone, water, cloth, NPCs, sprites
  TreeLeaf = 1, // deciduous tree leaves, branches, crowns, palms
  Conifer  = 2, // pine, fir, spruce needles
  Bush     = 3, // bushes, ferns, reeds, herbs, plants, grass tufts/spitzen
  Ivy      = 4, // wall-hugging ivy & hanging vines (minimal lean so they stay attached to walls)
  };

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
  // Strip Gothic per-room prefix `S:<ROOM>_` if present
  if(out.size() > 2 && out[0] == 'S' && out[1] == ':') {
    const auto us = out.find('_', 2);
    if(us != std::string::npos)
      out = out.substr(us + 1);
    }
  return out;
  }

inline bool has(std::string_view s, std::string_view needle) {
  return s.find(needle) != std::string_view::npos;
  }

inline bool isExcluded(std::string_view s) {
  if(s.empty())
    return true;
  // Bark, trunks, wood, architecture, ground terrain, water, fire, cloth, NPCs, decals, sprites
  if(has(s, "BARK") || has(s, "RINDE") || has(s, "STAMM") || has(s, "TRUNK") ||
     has(s, "STUMP") || has(s, "PLANK") || has(s, "BRETTER") || has(s, "BOARD") ||
     has(s, "FENCE") || has(s, "DOOR") || has(s, "ROOF") || has(s, "FLOOR") ||
     has(s, "BODEN") || has(s, "GROUND") || has(s, "PATH") || has(s, "SAND") ||
     has(s, "STEIN") || has(s, "STONE") || has(s, "ROCK") || has(s, "FELS") ||
     has(s, "MOUNTAIN") || has(s, "CLIFF") || has(s, "CAVE") || has(s, "WATER") ||
     has(s, "SWAMP") || has(s, "DUCKWEED") || has(s, "FIRE") || has(s, "LAVA") ||
     has(s, "SMOKE") || has(s, "FLAG") || has(s, "SAIL") || has(s, "BANNER") ||
     has(s, "ROPE") || has(s, "WEB") || has(s, "SPIDER") || has(s, "PORTAL") ||
     has(s, "STREET") || has(s, "LAMP") || has(s, "FLOWERPOT") || has(s, "POT") ||
     has(s, "WALL") || has(s, "HOUSE") || has(s, "HAUS") || has(s, "CASTLE") ||
     has(s, "MONASTERY") || has(s, "PFLASTER") || has(s, "TREE_QUAD") ||
     has(s, "HUM_") || has(s, "ITAR_") || has(s, "ARMOR") || has(s, "HEAD") ||
     has(s, "BODY") || has(s, "TRANS_") || has(s, "TERMITE") || has(s, "MUSHROOM"))
    return true;
  // Animated falling-leaf particle sprites (LEAF_A0..A13)
  if(s.rfind("LEAF_A", 0) == 0)
    return true;
  return false;
  }

inline Class classifyOne(std::string_view raw) {
  const std::string s = toUpperStem(raw);
  if(s.empty())
    return Class::None;
  // Wall ivy / hanging vines: check BEFORE generic WALL/HOUSE exclusions since NW_CITY_IVY_* contains CITY,
  // and OWODWAEFEU contains WA (wall). Exclude actual stone/moss walls (MOSSWALL).
  if((has(s, "IVY") || has(s, "EFEU") || has(s, "VINE") || has(s, "LIANE")) &&
     !has(s, "WALL") && !has(s, "STONE") && !has(s, "STEIN"))
    return Class::Ivy;

  if(isExcluded(s))
    return Class::None;

  // Conifers (pine / spruce / fir needles)
  if(has(s, "NEEDLE") || has(s, "PINE") || has(s, "TANNE") || has(s, "FICHTE") || has(s, "KIEFER"))
    return Class::Conifer;

  // Deciduous tree crowns, branches, leaves, palms
  if(has(s, "BRANCH") || has(s, "LEAVE") || has(s, "TREETOP") || has(s, "PALM") ||
     has(s, "BLATT") || has(s, "LAUB") || has(s, "KRONE") ||
     has(s, "NATURE_TREE") || has(s, "CANYONTREE") || has(s, "BIGTREE") ||
     has(s, "PCODWATREE") || has(s, "PCODFLTREE") || has(s, "NATURE_TREES"))
    return Class::TreeLeaf;

  // Bushes, ferns, reeds, plants, herbs, grass blade decals/spitzen (NOT solid ground GRASS/SWEETGRASS)
  if(has(s, "BUSH") || has(s, "BUSCH") || has(s, "HECKE") ||
     has(s, "FERN") || has(s, "FARN") || has(s, "REED") || has(s, "SCHILF") ||
     has(s, "PLANT") || has(s, "HERB") || has(s, "GRASS_SPITZEN"))
    return Class::Bush;

  return Class::None;
  }

} // namespace detail

inline Class classify(std::string_view matName, std::string_view texName) {
  if(const Class c = detail::classifyOne(texName); c != Class::None)
    return c;
  return detail::classifyOne(matName);
  }

inline FoliageWind::Params paramsFor(Class cls) {
  FoliageWind::Params p;
  if(cls == Class::None)
    return p;
  p.on     = true;
  p.anchor = FoliageWind::AnchorAuto;
  switch(cls) {
    case Class::TreeLeaf:
      p.wind         = 0.85f;
      p.flutter      = 1.05f;
      p.translucency = 0.56f;
      break;
    case Class::Conifer:
      p.wind         = 0.65f;
      p.flutter      = 0.72f;
      p.translucency = 0.42f;
      break;
    case Class::Bush:
      p.wind         = 1.05f;
      p.flutter      = 1.25f;
      p.translucency = 0.64f;
      break;
    case Class::Ivy:
      p.wind         = 0.30f;
      p.flutter      = 0.75f;
      p.translucency = 0.48f;
      break;
    case Class::None:
      p.on = false;
      break;
    }
  return p;
  }

inline FoliageWind::Params autoParams(std::string_view matName, std::string_view texName) {
  return paramsFor(classify(matName, texName));
  }

struct SwitchState final {
  bool ini = true;
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline std::atomic<int>& benchOverride() {
  static std::atomic<int> v{-1}; // -1 = default/ini/env, 0 = off, 1 = on
  return v;
  }

inline bool envSwitch(bool& out) {
  const char* e = std::getenv("OPENGOTHIC_FOLIAGE_AUTO");
  if(e == nullptr || e[0] == '\0')
    return false;
  const std::string_view v = e;
  if(v == "0" || v == "off" || v == "false") {
    out = false;
    return true;
    }
  if(v == "1" || v == "on" || v == "true") {
    out = true;
    return true;
    }
  return false;
  }

inline void setSwitch(bool ini) {
  switchState().ini = ini;
  }

inline void setBenchSwitch(int mode) {
  benchOverride().store(mode < 0 ? -1 : (mode != 0 ? 1 : 0), std::memory_order_relaxed);
  }

inline bool enabled() {
  const int ov = benchOverride().load(std::memory_order_relaxed);
  if(ov >= 0)
    return ov != 0;
  bool envVal = switchState().ini;
  if(envSwitch(envVal))
    return envVal;
  return switchState().ini;
  }

} // namespace FoliageAuto
