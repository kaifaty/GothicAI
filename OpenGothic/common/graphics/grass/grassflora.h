#pragma once

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

// Procedural botanical diversity for GrassAuto v2 (reports/render-features/2026-12-04-grass-auto-v2/README.md):
// wildflowers, woodland ferns and swamp cattails rendered as dedicated Batch::kind draws inside the existing
// 16-byte Grass::Blade buffer (0 B binary assets, zero warp divergence on regular grass blades).
//
// Switches:
//   [INTERNAL] grassFlora=1 (default)
//   OPENGOTHIC_GRASS_FLORA=0|1|off|on
//   bench `grass flora on|off|default`
namespace Grass {

constexpr uint8_t KindFlower  = 3; // meadow / woodland / marsh wildflowers (stem + angled blossom SDF card)
constexpr uint8_t KindFern    = 4; // arched pinnate woodland & swamp fern fronds
constexpr uint8_t KindCattail = 5; // tall swamp/marsh cattail reed stalks with velvety dark brown seedhead

constexpr float   CattailHeightStep = 0.50f; // cm per height byte (up to 127.5 cm)

enum class FloraStyle : uint8_t {
  None       = 0, // rye crops (KindEar), dry sterile ground or disabled
  Meadow     = 1, // daisy / chamomile, buttercup, clover/knapweed, rare poppy clusters
  Forest     = 2, // broad arched woodland ferns + sparse pale woodland anemones
  Transition = 3, // roadside chamomile & buttercups (sparser)
  Swamp      = 4, // tall cattails + swamp ferns + golden marsh marigolds
  Dry        = 5, // sparse dry steppe yarrow / pale golden thistle
  };

inline constexpr bool isFloraKind(uint8_t kind) {
  return kind==KindFlower || kind==KindFern || kind==KindCattail;
  }

inline constexpr float floraHeightStep(uint8_t kind) {
  return kind==KindCattail ? CattailHeightStep : 0.25f;
  }

struct FloraSwitch final {
  bool ini = true;
  };

inline FloraSwitch& floraSwitchState() {
  static FloraSwitch s;
  return s;
  }

inline std::atomic<int>& benchFloraState() {
  static std::atomic<int> v{-1}; // -1 = default/ini/env, 0 = off, 1 = on
  return v;
  }

// When the 3D ForestField single-species pack is active, suppress flat shader KindFern blades so
// half-buried procedural ferns on forest slopes never clash with true slope-seated 3D lacy ferns.
inline std::atomic<bool>& forestFernsSuppressedState() {
  static std::atomic<bool> v{false};
  return v;
  }

inline void setForestFernsSuppressed(bool suppressed) {
  forestFernsSuppressedState().store(suppressed, std::memory_order_relaxed);
  }

inline bool forestFernsSuppressed() {
  return forestFernsSuppressedState().load(std::memory_order_relaxed);
  }

inline bool parseFloraBool(std::string_view raw, bool& out) {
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

inline bool envFloraSwitch(bool& out) {
  const char* e = std::getenv("OPENGOTHIC_GRASS_FLORA");
  if(e==nullptr || e[0]=='\0')
    return false;
  return parseFloraBool(e, out);
  }

inline void setFloraSwitch(bool ini) {
  FloraSwitch s;
  s.ini = ini;
  envFloraSwitch(s.ini);
  floraSwitchState() = s;
  }

inline void setBenchFlora(int v) {
  benchFloraState().store(v<0 ? -1 : (v!=0 ? 1 : 0), std::memory_order_relaxed);
  }

inline bool floraEnabled() {
  const int ov = benchFloraState().load(std::memory_order_relaxed);
  if(ov>=0)
    return ov!=0;
  static const bool once = [] {
    bool envVal = floraSwitchState().ini;
    if(envFloraSwitch(envVal))
      floraSwitchState().ini = envVal;
    return true;
    }();
  (void)once;
  return floraSwitchState().ini;
  }

// Deterministic integer hash for natural 4..9 m botanical species pockets (matches grassplace.cpp unit lattice).
inline uint32_t floraCellHash(int32_t cx, int32_t cz, uint32_t salt) {
  uint32_t h = uint32_t(cx) * 0x9E3779B1u ^ uint32_t(cz) * 0x85EBCA77u ^ salt;
  h ^= h >> 15;
  h *= 0x2C1B3C6Du;
  h ^= h >> 12;
  h *= 0x297A2D39u;
  h ^= h >> 15;
  return h;
  }

inline int32_t floraFloorDiv(int32_t a, int32_t b) {
  const int32_t q = a / b;
  return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
  }

// Smooth 0..255 patch density for species clustering (cellUnits = patch size in 1/16 cm units).
inline uint32_t floraPatchDensity(int32_t xUnits, int32_t zUnits, int32_t cellUnits, uint32_t salt) {
  const int32_t cx = floraFloorDiv(xUnits, cellUnits);
  const int32_t cz = floraFloorDiv(zUnits, cellUnits);
  const int32_t tx = ((xUnits - cx * cellUnits) * 256) / cellUnits;
  const int32_t tz = ((zUnits - cz * cellUnits) * 256) / cellUnits;
  const int32_t sx = (tx * tx * (768 - 2 * tx)) >> 16;
  const int32_t sz = (tz * tz * (768 - 2 * tz)) >> 16;
  const int32_t a  = int32_t((floraCellHash(cx,     cz,     salt) >> 8) & 0xFFu);
  const int32_t b  = int32_t((floraCellHash(cx + 1, cz,     salt) >> 8) & 0xFFu);
  const int32_t c  = int32_t((floraCellHash(cx,     cz + 1, salt) >> 8) & 0xFFu);
  const int32_t d  = int32_t((floraCellHash(cx + 1, cz + 1, salt) >> 8) & 0xFFu);
  const int32_t top = a * (256 - sx) + b * sx;
  const int32_t bot = c * (256 - sx) + d * sx;
  return uint32_t((top * (256 - sz) + bot * sz) >> 16);
  }

struct FloraPick final {
  uint8_t kind    = 0;   // 0 = regular grass blade, else KindFlower / KindFern / KindCattail
  uint8_t species = 0;   // encoded into blade tint (0..15): flower palette / fern shade / cattail tone
  };

// Decide deterministically whether a placed clump/sward node becomes a flower, woodland fern or swamp cattail.
// Coordinates (xUnits, zUnits) are in 1/16 cm units; h is the node's 64-bit hash.
// Uses an independent mixed hash uncorrelated with grassplace.cpp density survival bits (`(h >> 20) & 1023`),
// keeping meadow wildflowers naturally scattered (~2.5..5.5% inside organic pockets) and ferns lush in forests.
inline FloraPick pickFlora(FloraStyle style, int32_t xUnits, int32_t zUnits, uint64_t h, bool onEdgeOrVerge) {
  FloraPick out;
  if(style==FloraStyle::None || onEdgeOrVerge)
    return out;

  // Independent 32-bit hash strictly uncorrelated with grassplace.cpp's survival roll `(h >> 20) & 1023`.
  const uint32_t fh     = floraCellHash(xUnits, zUnits, uint32_t(h ^ (h >> 32)) ^ 0xA511E9B3u);
  const uint32_t roll   = fh & 0x3FFu;          // uniform 0..1023 across surviving blades
  const uint32_t spMix  = (fh >> 10) & 0xFFu;   // per-blade species companion variation
  const uint32_t subVar = (fh >> 18) & 0x3u;    // 0..3 shade/petal variant

  // Organic 4.5 m & 7.5 m world-space smooth density fields (units = cm * 16).
  const uint32_t patchA = floraPatchDensity(xUnits, zUnits, 480 * 16, 0xF107u);
  const uint32_t patchB = floraPatchDensity(xUnits + 230 * 16, zUnits - 190 * 16, 720 * 16, 0xF219u);
  // Smooth organic species field (no hard square cell seams!).
  const uint32_t spField = floraPatchDensity(xUnits - 140 * 16, zUnits + 310 * 16, 850 * 16, 0xF331u);

  switch(style) {
    case FloraStyle::Meadow: {
      // Natural wildflower pockets: ~1.5..5.5% scattered blossoms inside blooming pockets (~95% stays lush green grass!).
      if(patchA > 136u) {
        const uint32_t prob = 14u + ((patchA - 136u) * 44u) / 120u; // ~1.4%..5.7% inside pockets
        if(roll < prob) {
          out.kind = KindFlower;
          // Smoothly blended species dominance + 25% natural companion mixing so patches never look like sharp tiles.
          const uint32_t pick = (spMix < 64u) ? ((spMix * 4u) & 0xFFu) : spField;
          if(pick < 118u)      out.species = uint8_t(0u + subVar);  // chamomile / oxeye daisy (dominant)
          else if(pick < 194u) out.species = uint8_t(4u + subVar);  // meadow buttercup
          else if(pick < 238u) out.species = uint8_t(8u + subVar);  // dusty wild clover / knapweed
          else                 out.species = uint8_t(12u + subVar); // rare field poppy / cornflower accent
          return out;
          }
        }
      return out;
      }
    case FloraStyle::Transition: {
      if(patchA > 152u) {
        const uint32_t prob = 10u + ((patchA - 152u) * 32u) / 104u; // ~1.0%..4.1%
        if(roll < prob) {
          out.kind = KindFlower;
          out.species = (spField < 156u) ? uint8_t(0u + subVar) : uint8_t(4u + subVar);
          return out;
          }
        }
      return out;
      }
    case FloraStyle::Forest: {
      // Shady arched woodland fern rosettes in forest pockets (~8..15% inside pockets) + rare pale woodland anemones.
      if(!forestFernsSuppressed() && patchB > 116u) {
        const uint32_t fernProb = 72u + ((patchB - 116u) * 86u) / 140u; // ~7%..15.4% inside fern pockets
        if(roll < fernProb) {
          out.kind    = KindFern;
          out.species = uint8_t((fh >> 18) & 15u);
          return out;
          }
        }
      if(patchA > 168u && roll >= 968u && roll < 996u) {
        out.kind    = KindFlower;
        out.species = uint8_t(0u + subVar); // sparse pale ivory woodland anemone / wood sorrel
        return out;
        }
      return out;
      }
    case FloraStyle::Swamp: {
      // Tall cattail reed clusters (~4..9%) + lush swamp ferns (~6%) + sparse golden marsh marigolds (~1.5%).
      if(patchA > 128u) {
        const uint32_t catProb = 36u + ((patchA - 128u) * 58u) / 128u;
        if(roll < catProb) {
          out.kind    = KindCattail;
          out.species = uint8_t((fh >> 18) & 15u);
          return out;
          }
        }
      if(!forestFernsSuppressed() && patchB > 132u && roll >= 512u && roll < 576u) {
        out.kind    = KindFern;
        out.species = uint8_t((fh >> 18) & 15u);
        return out;
        }
      if(patchB > 172u && roll >= 972u && roll < 996u) {
        out.kind    = KindFlower;
        out.species = uint8_t(4u + subVar); // golden marsh marigold
        return out;
        }
      return out;
      }
    case FloraStyle::Dry: {
      if(patchA > 172u && roll < 22u) {
        out.kind    = KindFlower;
        out.species = uint8_t(4u + subVar); // sparse hardy steppe yarrow
        return out;
        }
      return out;
      }
    case FloraStyle::None:
      return out;
    }
  return out;
  }

} // namespace Grass
