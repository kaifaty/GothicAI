#pragma once

#include "asset/material.h"
#include <cctype>
#include <initializer_list>
#include <string_view>

namespace LandscapeBlend {
namespace detail {

inline std::string toUpperAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char c : s)
    out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  return out;
  }

inline bool hasAny(std::string_view s, std::initializer_list<std::string_view> tokens) {
  for(auto tok : tokens)
    if(s.find(tok)!=std::string_view::npos)
      return true;
  return false;
  }

inline bool startsWithAny(std::string_view s, std::initializer_list<std::string_view> prefixes) {
  for(auto p : prefixes)
    if(s.size()>=p.size() && s.substr(0, p.size())==p)
      return true;
  return false;
  }

// Strip `S:<ROOM>_` room-copy prefix (same rule as scripts/content/world/world_classes.py).
// Rejects interior house rooms directly.
inline bool stripRoomPrefix(std::string_view upper, std::string_view& out, bool& isInteriorRoom) {
  isInteriorRoom = false;
  out = upper;
  if(upper.size()<3 || upper[0]!='S' || upper[1]!=':')
    return true;
  const size_t us = upper.find('_', 2);
  if(us==std::string_view::npos) {
    out = upper.substr(2);
    return true;
    }
  const std::string_view room = upper.substr(2, us - 2);
  if(hasAny(room, {"HAUS","HOUSE","CITY","TAVERN","KLOSTER","CASTLE","TOWER","SHIP","MONASTERY","HARBOUR"})) {
    isInteriorRoom = true;
    return false;
    }
  bool hasDigit = false;
  for(char c : room)
    if(c>='0' && c<='9') {
      hasDigit = true;
      break;
      }
  if(hasDigit || hasAny(room, {"CAVE","MINE","CRYPT","TOMB"}))
    out = upper.substr(us + 1);
  else
    out = upper.substr(2);
  return true;
  }

} // namespace detail

// Classify an opaque landscape material by Gothic texture name and material group.
// Mirrors scripts/content/world/world_classes.py (verified on 473,502 NEWWORLD triangles)
// and strictly excludes man-made buildings, cobbles, bridges, interiors, water and vegetation.
inline Class classify(std::string_view texName, asset::MaterialGroup group) {
  if(group==asset::MaterialGroup::WATER || texName.empty())
    return Class::None;

  const std::string upper = detail::toUpperAscii(texName);
  std::string_view name = upper;
  bool interior = false;
  if(!detail::stripRoomPrefix(upper, name, interior) || interior)
    return Class::None;

  // Strip extension if present (.TGA, .TEX, etc.)
  if(const size_t dot = name.rfind('.'); dot!=std::string_view::npos)
    name = name.substr(0, dot);

  // 1. Water & transparency decals
  if(detail::hasAny(name, {"WATER","OWODWFALL","LOOKTHROUGH"}))
    return Class::None;

  // 2. Vegetation / alpha / decals (never landscape ground)
  const bool isVeg = detail::hasAny(name, {
    "TREE","BRANCH","BUSH","PLANT","LEAVE","BARK","DUCKWEED","SEEROSE",
    "GRASS_DECAL","FULLALPHA","FERN","FARN","IVY","LEAF","REED","SCHILF",
    "VINE","LIANE","WEED","ALPHA","DECAL","MUSHROOM","ROPE","SPIDER","WEB"
    });
  if(isVeg && !detail::hasAny(name, {"SWEETGRASS","DARKWOOD_TREE_QUAD"}))
    return Class::None;

  // 3. Man-made architecture, cobbles, wood, bridges, interiors (STRICT EXCLUSION)
  if(detail::hasAny(name, {
    "CITY","HARBOUR","MONASTERY","SHIP","MAYA","XARDAS","BAUERNHAUS",
    "STONEWALL","ROOF","OLDSTONEPATH","STONEPATH","PFLASTER","FACHWERK",
    "DUNGEON","BODENDIELEN","HOUSE","HAUS","TOWER","FENCE","BRIDGE",
    "STAIR","WOODPLANK","WOODWALL","WOODFLOOR","WOODROOF","FLOOR",
    "CASTLE","KLOSTER","BRETTER","OC_","OM_","OW_MISC","NW_MISC",
    "STONEGROUND","GROUNDSTONES","FOREST_STONE","BRICK","TILE",
    "CARPET","PLANK","GATE","DOOR","WINDOW","CHURCH","SHRINE",
    "STATUE","PILLAR","COLUMN","RUIN"
    }))
    return Class::None;
  if(name.find("WOOD")!=std::string_view::npos && name.find("DARKWOOD")==std::string_view::npos)
    return Class::None;

  // Generic WALL is man-made unless it is an explicit natural cliff/cave wall.
  if(name.find("WALL")!=std::string_view::npos &&
     !detail::hasAny(name, {"CAVEWALL","CANYONWALL","WALL_TRANS","WALLTRANS"}))
    return Class::None;

  // 4. Strip rocks with artist-painted grass rims (preserve grass rim, biplanar-project rock body)
  if(detail::hasAny(name, {"STEIN_04","WALL_TRANS","WALLTRANS"}))
    return Class::RockStripBoth;
  if(detail::hasAny(name, {"STEIN_02"}))
    return Class::RockStrip;

  // 5. Directional paths, plowed fields & shore strips (keep authored mesh UV!)
  if(detail::hasAny(name, {"GRASSPATH","_PATH","PATH_","ACKER","FIELD","SEESTRAND","STRAND"}))
    return Class::Path;

  // 6. Natural rocks, cliffs, mountains, cave walls
  const bool isRock = detail::hasAny(name, {
    "STEIN","FELS","MOUNTAIN","CAVEWALL","SURROUNDING","OMWA",
    "ROCK","LAVA","CLIFF","STONE_BIG","VOLCANO","NATURESTONE","CANYONWALL"
    });
  if(isRock && !detail::hasAny(name, {"BODEN","GROUND","PATH"}))
    return Class::Rock;

  // 7. Natural isotropic ground (grass, forest floor, dirt, sand, mud, snow)
  const bool isGround = detail::hasAny(name, {
    "GRASS","WALDBODEN","SAND","KIES","BODEN_","_BODEN","WBODEN",
    "SEEBODEN","SWEETGRASS","WASTELAND","GROUND","DIRT","LEHM","ERDE",
    "MEADOW","MOOR","SNOW","SCHNEE","DARKWOOD_TREE_QUAD","SWAMPGROUND"
    });
  if(isGround)
    return Class::Ground;

  // 8. Remaining OW/NW nature stones or OW dragon-area rock/ground
  if(detail::startsWithAny(name, {"NW_NATURE","OW_NATURE","OW_SURFACE","OW_ICEDRAGON",
                                  "OW_STONEDRAGON","OW_SWAMPDRAGON","OW_FIREDRAGON",
                                  "OW_FOREST","OWODWA","OWODFL"})) {
    if(name.find("STONE")!=std::string_view::npos || group==asset::MaterialGroup::STONE)
      return Class::Rock;
    if(group==asset::MaterialGroup::EARTH)
      return Class::Ground;
    }

  return Class::None;
  }

// Deterministic world-space repeat period in centimetres (invariant across chunks!).
inline uint16_t tilePeriodCm(Class cls, std::string_view texName) {
  if(isRockClass(cls)) {
    const std::string upper = detail::toUpperAscii(texName);
    if(detail::hasAny(upper, {"STEIN_07","SURROUNDING","MOUNTAIN"}))
      return 1150u; // distant mountain faces
    if(detail::hasAny(upper, {"CAVEWALL","VOLCANO"}))
      return 420u;
    return 520u;    // near Khorinis cliffs (matches STEIN_03 / b3-rock-material ~5-5.75 m)
    }
  if(cls==Class::Ground) {
    const std::string upper = detail::toUpperAscii(texName);
    if(detail::hasAny(upper, {"SAND","KIES","SEEBODEN"}))
      return 340u;
    if(detail::hasAny(upper, {"DARKWOOD","FOREST"}))
      return 380u;
    return 400u;    // Khorinis meadow/grass/dirt (~4.0 m, ~125 px/m on 512px base)
    }
  return 400u;
  }

} // namespace LandscapeBlend
