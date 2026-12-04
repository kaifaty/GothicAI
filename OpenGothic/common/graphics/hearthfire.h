#pragma once

#include <cstdint>
#include <cstdlib>
#include <string_view>

// World-wide automatic modern procedural HDR fire & breathing hearth embers (HearthFireAuto).
// Upgrades vanilla Gothic additive fire sprites/PFX (without authored particles.d flipbook/hdr)
// and solid fireplace/brazier/stove/lava coal beds (without manual materials.json emissive ORM).
//
// Research note: reports/render-features/2026-12-03-hearth-fire/README.md
//
// Switches:
//   [INTERNAL] hearthFire=1 (default)
//   OPENGOTHIC_HEARTH_FIRE=0|1|off|on
//   bench `hearthfire on|off|default`
namespace HearthFire {

// Must stay in sync with HearthFlame* constants in shader/materials/hearth_fire.glsl.
enum class FlameStyle : uint8_t {
  None          = 0, // non-fire or static glow / non-additive / haze
  FlameTongue   = 1, // vanilla campfires, hearths, braziers, torches, candles, burning bodies
  EmberGlow     = 2, // vanilla additive glowing coal/ember/flare/lava-outburst sprites
  FireballSpell = 3, // vanilla isotropic 3D turbulent fireballs / fire rain spells
  FlipbookFlame = 4, // remastered particles.d fire flipbooks: flow-advected frames + 3D warp + crisp detail
  };

// Packs FlameStyle (bits 0..7) and atlas grid cols/rows (bits 8..15, 16..23) into PushPfx::fireStyle.
inline uint32_t packFlamePush(FlameStyle style, uint8_t flipCols = 0, uint8_t flipRows = 0) {
  if(style == FlameStyle::None)
    return 0u;
  if(style == FlameStyle::FlipbookFlame)
    return uint32_t(style) | (uint32_t(flipCols) << 8u) | (uint32_t(flipRows) << 16u);
  return uint32_t(style);
  }

// Must stay in sync with HearthEmber* constants in shader/materials/hearth_fire.glsl.
enum class EmberStyle : uint8_t {
  None          = 0,
  FireplaceCoal = 1, // MOSTFIREPLACE02, MOWOFIREPLACE01 (bottom-right charcoal bed)
  BrazierCoal   = 2, // MOMEBRAZIER (bottom-left coal plate)
  StoveGrate    = 3, // OBJ_CITY_STOVE_01 (circular iron grate over burning coals)
  StoveDoor     = 4, // OBJ_CITY_STOVE_02 (oval furnace door ember vents)
  LavaFlow      = 5, // TPL_LAVA* (animated molten lava veins)
  };

inline bool containsUpper(std::string_view haystack, std::string_view needle) {
  if(needle.empty() || needle.size() > haystack.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool ok = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      char a = haystack[i + j];
      if(a >= 'a' && a <= 'z')
        a = char(a - ('a' - 'A'));
      if(a != needle[j]) {
        ok = false;
        break;
        }
      }
    if(ok)
      return true;
    }
  return false;
  }

inline std::string_view baseStem(std::string_view path) {
  const size_t slash = path.find_last_of("/\\");
  if(slash != std::string_view::npos)
    path = path.substr(slash + 1);
  const size_t dot = path.find_last_of('.');
  if(dot != std::string_view::npos)
    path = path.substr(0, dot);
  return path;
  }

// Classifies an additive PFX emitter or VisualDecal fire sprite into a HearthFire flame style:
//   - Multi-frame remastered particles.d fire flipbooks (OWN_CAMP_FLAME, OWN_TORCH_FLAME, OWN_BRAZIER_*,
//     OWN_HEARTH_*, OWN_LAMP_CANDLE, OWN_POT_FIRE_FB) -> FlipbookFlame (optical-flow upward advection +
//     3D world-space UV warp + crisp sub-texel filament detail while keeping authored HDR & palette).
//   - Un-remastered vanilla additive fire sprites/PFX (without explicit hdr) -> FlameTongue / EmberGlow / FireballSpell.
inline FlameStyle classifyFlame(std::string_view dbgName,
                                std::string_view visTexName,
                                bool isAdditive,
                                bool hasMultiFrameFlipbook,
                                bool hasExplicitHdr,
                                bool hasHaze) {
  if(!isAdditive || hasHaze)
    return FlameStyle::None;

  const std::string_view d = baseStem(dbgName);
  const std::string_view t = baseStem(visTexName);

  auto hasEither = [&](std::string_view needle) {
    return containsUpper(d, needle) || containsUpper(t, needle);
    };

  // Explicit exclusions: smoke, haze, sparks, trails, marks, lights, water, ice, non-fire magic.
  if(hasEither("SMOKE") || hasEither("HAZE") || hasEither("SPARK") || hasEither("TRAIL") ||
     hasEither("TAIL") || hasEither("MARK") || hasEither("DUST") || hasEither("FOG") ||
     hasEither("MIST") || hasEither("STEAM") || hasEither("WATER") || hasEither("SPLASH") ||
     hasEither("SNOW") || hasEither("ICE") || hasEither("LIGHTNING") || hasEither("FLASH") ||
     hasEither("HEAL") || hasEither("SLEEP") || hasEither("TELEPORT") || hasEither("SHRINK") ||
     hasEither("WIND") || hasEither("SHADOW") || hasEither("BLUE") || hasEither("OREGLOW") ||
     hasEither("LABGLOW") || hasEither("GLOWWORM") || hasEither("SIMPLEGLOW"))
    return FlameStyle::None;

  // Remastered multi-frame particles.d fire flipbooks: preserve authored art & HDR curve while adding
  // rising optical-flow frame advection, coherent 3D UV warp, and crisp close-up detail.
  if(hasMultiFrameFlipbook) {
    if(hasEither("LAMP_GLOW"))
      return FlameStyle::None;
    if(hasEither("FLAME") || hasEither("FIRE") || hasEither("LICK") || hasEither("CANDLE") ||
       hasEither("TORCH") || hasEither("CAMP") || hasEither("BRAZIER") || hasEither("HEARTH") ||
       hasEither("FORGE") || hasEither("PYRO") || hasEither("BURN"))
      return FlameStyle::FlipbookFlame;
    return FlameStyle::None;
    }

  // Non-flipbook effects with explicit particles.d "hdr" keep their authored curve untouched.
  if(hasExplicitHdr)
    return FlameStyle::None;

  // Exclude LIGHT emitters unless texture itself is an explicit flame sprite.
  if(containsUpper(d, "LIGHT") && !containsUpper(t, "FLAME") && !containsUpper(t, "FIRE_COMPLETE") &&
     !containsUpper(t, "FIRETEXTURE"))
    return FlameStyle::None;

  // Fireball / fire-rain spells: isotropic radial turbulent fire instead of upright hearth tongues.
  if(hasEither("FIREBALL") || hasEither("FIRERAIN") || hasEither("PYRO") || hasEither("FIRESTORM"))
    return FlameStyle::FireballSpell;

  // Glowing additive ember/coal/flare sprites.
  if(hasEither("COALGLOW") || hasEither("LAVAOUTBURST") || hasEither("FIREFLARE") ||
     hasEither("REDGLOW"))
    return FlameStyle::EmberGlow;

  // Vanilla Gothic hearth, campfire, brazier, torch, candle, and burning-body flame sprites/PFX.
  if(hasEither("FIRE_COMPLETE") || hasEither("FIRETEXTURE") || hasEither("TORCHFLAME") ||
     hasEither("FIRE2_") || hasEither("HUMANBURN") || hasEither("FLAME") ||
     containsUpper(d, "FIRE_HOT") || containsUpper(d, "FIRE_MEDIUM") ||
     containsUpper(d, "FIRE_SMALL") || containsUpper(d, "FIRE_BIG") ||
     containsUpper(d, "FIRE_CAMP") || containsUpper(d, "FIRE_TORCH") ||
     containsUpper(d, "FIRE_HEARTH") || containsUpper(d, "FIRE_BRAZIER") ||
     containsUpper(d, "FIRE_FORGE") || containsUpper(d, "OWN_POT_FIRE") ||
     containsUpper(d, "CAMPFIRE") || containsUpper(d, "TORCH_FIRE") ||
     containsUpper(d, "PFX_FIRE") || containsUpper(d, "BURN"))
    return FlameStyle::FlameTongue;

  return FlameStyle::None;
  }

// Classifies vanilla Gothic opaque hearth, brazier, stove, and lava meshes into breathing ember styles.
// Audited visually against base cache DDS textures (reports/render-features/2026-12-03-hearth-fire/README.md).
inline EmberStyle classifyEmber(std::string_view matName, std::string_view texName) {
  const std::string_view t = baseStem(texName);
  const std::string_view m = baseStem(matName);

  auto has = [&](std::string_view needle) {
    return containsUpper(t, needle) || containsUpper(m, needle);
    };

  if(has("MOSTFIREPLACE02") || has("MOWOFIREPLACE01"))
    return EmberStyle::FireplaceCoal;
  if(has("MOMEBRAZIER"))
    return EmberStyle::BrazierCoal;
  if(has("OBJ_CITY_STOVE_01"))
    return EmberStyle::StoveGrate;
  if(has("OBJ_CITY_STOVE_02"))
    return EmberStyle::StoveDoor;
  if(has("TPL_LAVA"))
    return EmberStyle::LavaFlow;

  return EmberStyle::None;
  }

inline bool autoEmberParams(std::string_view matName,
                            std::string_view texName,
                            uint8_t& outStyle,
                            float& outEmissive,
                            bool animatedOnly = false) {
  const EmberStyle st = classifyEmber(matName, texName);
  if(st == EmberStyle::None)
    return false;
  if(animatedOnly && st != EmberStyle::LavaFlow)
    return false;
  if(!animatedOnly && st == EmberStyle::LavaFlow)
    return false;

  outStyle = uint8_t(st);
  switch(st) {
    case EmberStyle::FireplaceCoal: outEmissive = 0.85f; break;
    case EmberStyle::BrazierCoal:   outEmissive = 0.90f; break;
    case EmberStyle::StoveGrate:    outEmissive = 0.95f; break;
    case EmberStyle::StoveDoor:     outEmissive = 0.85f; break;
    case EmberStyle::LavaFlow:      outEmissive = 1.00f; break;
    case EmberStyle::None:          return false;
    }
  return true;
  }

struct SwitchState final {
  bool ini   = true;
  int  bench = -1; // -1: default, 0: off, 1: on
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline bool envSwitch(bool& out) {
  const char* e = std::getenv("OPENGOTHIC_HEARTH_FIRE");
  if(e == nullptr)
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
  switchState().bench = mode;
  }

inline bool enabled() {
  const auto& s = switchState();
  if(s.bench >= 0)
    return s.bench != 0;
  bool envVal = s.ini;
  if(envSwitch(envVal))
    return envVal;
  return s.ini;
  }

} // namespace HearthFire
