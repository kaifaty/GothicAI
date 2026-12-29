#pragma once

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <string_view>

#include "asset/material.h"
#include "graphics/grass/grassflora.h"
#include "graphics/grass/grassmaterial.h"

// World-wide automatic GPU grass biome classifier and interactive hero grass-bending settings
// (reports/render-features/2026-12-02-worldwide-grass/README.md; docs/grass-plan.md).
//
// Switches:
//   [INTERNAL] grassAuto=1 (default) / JIVAT_GRASS_AUTO=0|1
//   [INTERNAL] grassBend=1 (default) / JIVAT_GRASS_BEND=0|1 / bench `grass bend on|off|default`
namespace Grass {

enum class Biome : uint8_t {
  None       = 0,
  Meadow     = 1, // lush open meadows (SWEETGRASS, WALDBODEN_03 fallback, OWODFLGRASS, NW_SEQ_GROUND_01/02)
  Forest     = 2, // dark forest & woodland undergrowth (DARKWOOD_BODEN, WBODEN_VAR, OW_FOREST_FORESTGROUND)
  Transition = 3, // soft grass transitions to gravel, shores, plowed fields & forest paths
  Swamp      = 4, // tall marsh sedge & mossy damp ground (SWAMPGROUND, PCODFLSWAMP, WATERFALL_MOSS)
  Dry        = 5, // sparse hardy steppe tufts (OW_SURFACE_GRASSSTONES, DRYGROUND, NW_SEQ_GROUND_04)
  };

// Interactive hero parting radius in cm (used by World::updateLandscape -> SceneGlobals::setGrassBender).
constexpr float BendRadiusCm = 75.f;

struct AutoSwitch final {
  bool autoGrass = true;
  bool bend      = true;
  };

inline AutoSwitch& autoSwitchState() {
  static AutoSwitch s;
  return s;
  }

inline std::atomic<int>& benchBendState() {
  static std::atomic<int> v{-1}; // -1 = default/ini/env, 0 = off, 1 = on
  return v;
  }

inline bool parseBoolSwitch(std::string_view raw, bool& out) {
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

inline bool envAutoSwitch(bool& out) {
  const char* e = std::getenv("JIVAT_GRASS_AUTO");
  if(e==nullptr || e[0]=='\0')
    return false;
  return parseBoolSwitch(e, out);
  }

inline bool envBendSwitch(bool& out) {
  const char* e = std::getenv("JIVAT_GRASS_BEND");
  if(e==nullptr || e[0]=='\0')
    return false;
  return parseBoolSwitch(e, out);
  }

inline void setAutoSwitch(bool autoIni, bool bendIni) {
  AutoSwitch s;
  s.autoGrass = autoIni;
  s.bend      = bendIni;
  envAutoSwitch(s.autoGrass);
  envBendSwitch(s.bend);
  autoSwitchState() = s;
  }

inline bool autoEnabled() {
  static const bool once = [] {
    AutoSwitch s = autoSwitchState();
    const bool gotAuto = envAutoSwitch(s.autoGrass);
    const bool gotBend = envBendSwitch(s.bend);
    if(gotAuto || gotBend)
      autoSwitchState() = s;
    return true;
    }();
  (void)once;
  return autoSwitchState().autoGrass;
  }

inline bool bendEnabled() {
  const int ov = benchBendState().load(std::memory_order_relaxed);
  if(ov>=0)
    return ov!=0;
  (void)autoEnabled();
  return autoSwitchState().bend;
  }

inline void setBenchBend(int v) {
  benchBendState().store(v<0 ? -1 : (v!=0 ? 1 : 0), std::memory_order_relaxed);
  }

namespace auto_detail {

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

inline std::string_view stripExtension(std::string_view s) {
  const size_t dot = s.rfind('.');
  if(dot!=std::string_view::npos)
    return s.substr(0, dot);
  return s;
  }

inline std::string_view stripRoomPrefix(std::string_view s) {
  if(s.size()>=2 && s[0]=='S' && s[1]==':') {
    const size_t us = s.find('_', 2);
    if(us!=std::string_view::npos && us+1<s.size())
      return s.substr(us+1);
    return s.substr(2);
    }
  if(s.size()>=2 && s[0]=='P' && s[1]==':')
    return s.substr(2);
  return s;
  }

} // namespace auto_detail

// True for Gothic interior / cave room copies ("S:TROLLCAVE04_...", "S:HAUS01_...", etc.)
// so caves, crypts, mines and buildings never grow outdoor grass even when reusing earth textures.
inline bool isExcludedRoom(std::string_view materialName) {
  if(materialName.size()<2)
    return false;
  const std::string up = auto_detail::toUpperAscii(materialName);
  if(up.size()<2 || up[0]!='S' || up[1]!=':')
    return false;
  const size_t us = up.find('_', 2);
  const std::string_view room = us!=std::string_view::npos ? std::string_view(up).substr(2, us-2)
                                                            : std::string_view(up).substr(2);
  return auto_detail::hasAny(room, {
      "CAVE", "HAUS", "HOUSE", "KRYPTA", "CRYPT", "MINE", "DUNGEON", "TOWER",
      "CELLAR", "TAVERNE", "TEMPLE", "SHRINE", "ROOM", "INN", "CHURCH", "CHAPEL",
      "MONASTERY", "LIBRARY", "SEWER", "SHIP", "CASTLE", "PALACE", "BARRACKS",
      "FORT", "PYRAMID", "TOMB", "ADANOS", "CITADEL", "CATHEDRAL", "HALL"
    });
  }

inline Biome classifyBiome(std::string_view textureName,
                           std::string_view materialName = {},
                           asset::MaterialGroup group = asset::MaterialGroup::UNDEFINED) {
  if(textureName.empty())
    return Biome::None;
  if(group==asset::MaterialGroup::WATER || group==asset::MaterialGroup::METAL ||
     group==asset::MaterialGroup::WOOD  || group==asset::MaterialGroup::SNOW)
    return Biome::None;
  if(isExcludedRoom(materialName))
    return Biome::None;

  const std::string upper = auto_detail::toUpperAscii(textureName);
  const std::string_view name = auto_detail::stripExtension(auto_detail::stripRoomPrefix(upper));
  if(name.empty())
    return Biome::None;

  // Hard exclusions: water, effects, decals, alpha cards, sky blockers.
  if(auto_detail::hasAny(name, {
      "WATER", "WFALL", "SEA_", "_SEA", "LAKE", "OCEAN", "SWAMP_A", "LOOKTHROUGH",
      "SUN_BLOCKER", "LIGHTDECAL", "DECAL", "FULLALPHA", "ALPHA", "SPITZEN", "GHOST"
    }))
    return Biome::None;

  // Hard exclusions: vegetation shells (except DARKWOOD_TREE_QUAD forest floor).
  if(name.find("DARKWOOD_TREE_QUAD")==std::string_view::npos &&
     auto_detail::hasAny(name, {
      "TREE", "BRANCH", "BUSH", "PLANT", "LEAVE", "LEAF", "BARK", "DUCKWEED",
      "SEEROSE", "FERN", "FARN", "IVY", "REED", "SCHILF", "VINE", "LIANE",
      "WEED", "MUSHROOM", "ROPE", "SPIDER", "WEB"
    }))
    return Biome::None;

  // Hard exclusions: man-made architecture, interiors, custom OWN_ assets.
  if(auto_detail::hasAny(name, {
      "CITY", "HARBOUR", "HAFEN", "MONASTERY", "KLOSTER", "SHIP", "MAYA",
      "XARDAS", "BAUERNHAUS", "STONEWALL", "ROOF", "WALL", "OLDSTONEPATH",
      "FACHWERK", "DUNGEON", "BODENDIELEN", "DIELEN", "HOUSE", "HAUS",
      "TOWER", "FENCE", "BRIDGE", "STAIR", "FLOOR", "CASTLE", "TAVERNE",
      "BROKENSTONE", "DRAGONISLAND", "OLDCAMP", "BRETTER", "OC_", "OM_",
      "OCOD", "OW_MISC", "NW_MISC", "OWN_", "WOODPLANK", "WOODWALL", "WOODFLOOR",
      "WOODROOF", "WOODBEAM"
    }))
    return Biome::None;

  // Hard exclusions: burned earth, wasteland, volcano, snow, ice, dragon lairs, rocks/cliffs.
  if(auto_detail::hasAny(name, {
      "BURNED", "WASTELAND", "WSTELAND", "VOLCANO", "LAVA", "SNOW", "SCHNEE",
      "ICEDRAGON", "ICECAVE", "FIREDRAGON", "BONESDRAGON", "STONEDRAGON",
      "STEIN", "FELS", "MOUNTAIN", "CANYONWALL", "CAVEWALL", "ROCK", "CLIFF",
      "STONE_01", "STONE_BIG", "GROUNDSTONES", "OMWA", "GOLEM", "CRYSTAL",
      "NATURESTONE", "WALLTRANS", "WALL_TRANS"
    }))
    return Biome::None;

  // Hard exclusions: bare sand, gravel, seabed, stream bed, plowed fields (keeping explicit grassy transitions).
  if(auto_detail::hasAny(name, {"SAND", "SEEBODEN", "STREAM_GROUND", "GEROLL"}))
    return Biome::None;
  if(name.find("STRAND")!=std::string_view::npos &&
     name.find("TRANS_BODEN")==std::string_view::npos)
    return Biome::None;
  if(name.find("KIES")!=std::string_view::npos &&
     name.find("WALDBODEN")==std::string_view::npos)
    return Biome::None;
  if(name.find("ACKER")!=std::string_view::npos &&
     name.find("WALDBODEN_TRANS")==std::string_view::npos)
    return Biome::None;

  // Hard exclusions: roads and paths (keeping explicit grassy roadside transitions & OW stony green path).
  const bool grassRoadTrans =
      name.find("PATH_5_TO_GROUND_TRANS")!=std::string_view::npos ||
      name.find("PATH_TO_DARKW_TRANS")!=std::string_view::npos ||
      name.find("TRANS_PATH_07_TO_DARKW")!=std::string_view::npos ||
      name.find("PATHGREENSTONES")!=std::string_view::npos;
  if(!grassRoadTrans &&
     auto_detail::hasAny(name, {"PATH", "GRASSPATH", "GRAVELPATH", "ENDPATH"}))
    return Biome::None;

  // Positive biome rules (most specific first).
  if(auto_detail::hasAny(name, {"SWAMPGROUND", "PCODFLSWAMP"}))
    return Biome::Swamp;

  if(auto_detail::hasAny(name, {
      "WALDBODEN_TRANS", "TRANS_KIES_WALDBODEN", "SEESTRAND_TRANS_BODEN",
      "PATH_5_TO_GROUND_TRANS", "PATH_TO_DARKW_TRANS", "TRANS_PATH_07_TO_DARKW",
      "OW_FOREST_TRANS", "NW_SEQ_NATURE_GROUNDTRANS"
    }))
    return Biome::Transition;

  if(auto_detail::hasAny(name, {
      "DARKWOOD_BODEN", "DARKWOOD_TREE_QUAD", "WBODEN_VAR", "OW_FOREST_FORESTGROUND"
    }))
    return Biome::Forest;

  if(auto_detail::hasAny(name, {
      "OW_SURFACE_GRASSSTONES", "OW_SURFACE_DRYGROUND", "OW_SURFACE_TRANS_DRYGROUND",
      "OW_SURFACE_PATHGREENSTONES", "OWODWAGRASSMISLOP", "NW_SEQ_GROUND_04"
    }))
    return Biome::Dry;

  if(auto_detail::hasAny(name, {
      "SWEETGRASS", "WALDBODEN", "OWODFLGRASS", "OWODPAIGRASS",
      "NW_SEQ_GROUND_01", "NW_SEQ_GROUND_02", "MEADOW"
    }))
    return Biome::Meadow;

  return Biome::None;
  }

inline Params biomeParams(Biome biome) {
  Params p;
  switch(biome) {
    case Biome::None:
      return p;
    case Biome::Meadow:
      p.on           = true;
      p.density      = 1.00f;
      p.height       = 22.f;
      p.clumps       = 1.00f;
      p.slope        = 35.f;
      p.edge         = 150.f;
      p.wind         = 1.05f;
      p.translucency = 0.62f;
      p.flora        = uint8_t(FloraStyle::Meadow);
      return p;
    case Biome::Forest:
      p.on           = true;
      p.density      = 0.72f;
      p.height       = 17.f;
      p.clumps       = 0.90f;
      p.slope        = 32.f;
      p.edge         = 130.f;
      p.wind         = 0.75f;
      p.translucency = 0.50f;
      p.flora        = uint8_t(FloraStyle::Forest);
      return p;
    case Biome::Transition:
      p.on           = true;
      p.density      = 0.55f;
      p.height       = 14.f;
      p.clumps       = 0.72f;
      p.slope        = 30.f;
      p.edge         = 110.f;
      p.wind         = 0.90f;
      p.translucency = 0.55f;
      p.flora        = uint8_t(FloraStyle::Transition);
      return p;
    case Biome::Swamp:
      p.on           = true;
      p.density      = 0.92f;
      p.height       = 28.f;
      p.clumps       = 1.00f;
      p.slope        = 30.f;
      p.edge         = 120.f;
      p.wind         = 1.15f;
      p.translucency = 0.58f;
      p.flora        = uint8_t(FloraStyle::Swamp);
      return p;
    case Biome::Dry:
      p.on           = true;
      p.density      = 0.45f;
      p.height       = 14.f;
      p.clumps       = 0.95f;
      p.slope        = 28.f;
      p.edge         = 120.f;
      p.wind         = 0.95f;
      p.translucency = 0.48f;
      p.flora        = uint8_t(FloraStyle::Dry);
      return p;
    }
  return p;
  }

inline Params autoParams(const asset::Material& m) {
  if(m.alpha_func!=asset::AlphaFunction::NONE && m.alpha_func!=asset::AlphaFunction::DEFAULT)
    return {};
  // Gothic ZEN materials carry leftover Spacer wave_max_amplitude (e.g. 1589, 30) when wave_mode==NONE.
  if(m.wave_mode!=asset::WaveMode::NONE || m.texture_anim_fps>0.f)
    return {};
  return biomeParams(classifyBiome(m.texture, m.name, m.group));
  }

} // namespace Grass
