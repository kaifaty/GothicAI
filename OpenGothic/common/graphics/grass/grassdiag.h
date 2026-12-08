#pragma once

#include <Tempest/Log>

#include <array>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// What the look of the grass is measured with (reports/engine/2026-11-14-grass-system, "Круг правки вида"). Nothing
// here changes a frame until a bench asks: `grass parts <mask>`, OPENGOTHIC_GRASS_PATCH, OPENGOTHIC_GRASS_FINE and
// OPENGOTHIC_GRASS_BROAD.
namespace Grass {

// Parts of the look a bench switches off one at a time, to weigh what each does to the tone; the last two measure
// the share of the ground the blades cover. GrassPart* of shader/grass/grass_common.glsl
enum Part : uint32_t {
  PartGroundShade = 1,   // the ground between the blades in their shade
  PartFar         = 2,   // the ground's look of the grass from afar
  PartTip         = 4,   // the tips' tint
  PartRoot        = 8,   // the blade's darker root
  PartRootAo      = 16,  // the ambient shade at the root
  PartNormal      = 32,  // the blade's own share of its normal: the ground's alone
  PartPaint       = 64,  // blades red, the ground in bands of the distance from the camera, the rest black
  PartHide        = 128, // no blades: the bands alone
  PartCover       = 256, // the meadow's own ground painted by its cover: sward green, earth red (grass_layers.glsl)
  PartBands       = 512, // the ground of the grass painted by the bands of its distance (grassPaintFarBand), the
                         // blades as they are; with PartHide the whole ground (reports/engine/2026-11-18-grass-volume)
  // Bit 10 (1024): disable lush velvet ground bounce & 2D far-hill wind waves (OPENGOTHIC_GRASS_VELVET_GROUND=0)
  PartVelvetGround = 1024,
  PartLayers      = 4096, // a ground with its own layers as a painted ground: no layers, its blades as there
  PartCells       = 8192, // with the mask's paint (1+64+128): squares of 0.5 m in red, of 5 m in green, by the world's x and z
  PartTrack       = 16384, // a road with `track` as with its `verge` alone: the painted road and the strip (grass_track.glsl)
  PartOffscreen   = 32768, // the blades go through the whole vertex stage and then leave the screen: nothing is rasterised,
                           // so a frame less this one is the blades' rasterising and pixels, this one less PartHide their vertex stage
  PartTrackWander = 1u << 16,
  PartTrackFade   = 1u << 17,
  PartTrackRagged = 1u << 18,
  PartTrackOrm    = 1u << 19,
  PartTrackColor  = 1u << 20,
  PartTrackSpots  = 1u << 21,
  PartTrackTone   = 1u << 22,
  PartTrackForm   = 1u << 23,
  PartTrackGrain  = 1u << 24,
  PartGroundPaint   = 1u << 25,
  PartGroundBorder  = 1u << 26,
  PartGroundBare    = 1u << 27,
  PartGroundBetween = 1u << 28,
  PartGroundFarSward = 1u << 29,
  PartGroundMaps    = 1u << 30,
  PartGroundDetail  = 1u << 31,
  PartAll         = 0xFFFFFFFFu,
  PartViewMask    = PartAll & ~0xFFFFu,
  };

inline uint32_t& benchPartsOff() {
  static uint32_t mask = 0;
  return mask;
  }

// SceneDesc::grassRing.w carries the low bits as 1 + 2*mask. The upper bits use SceneDesc::viewFlags.
inline uint32_t partsOff() {
  return benchPartsOff() & 0xFFFFu;
  }

// OPENGOTHIC_GRASS_ORDER=0: submit grass draws in cell traversal order
inline bool orderOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_ORDER");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_SQUARES=0: a cell is drawn and thinned whole, as before the squares (reports/engine/2026-11-17-
// grass-cost): the pair of their measure
inline bool squaresOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_SQUARES");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// The measures of reports/render-features/2026-12-05-grass-shape-opt, each with its own switch for the pair of its
// measure. OPENGOTHIC_GRASS_PLAIN=0: plain blades go through the shader of the ears and flora (with `discard`), as
// before the split
inline bool plainOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_PLAIN");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_SQUARE_LINKS=0: the links of a blade are its cell's, not its 2 m square's
inline bool squareLinksOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_SQUARE_LINKS");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_TIGHT=0: a square's view box and its nearest point as before: the cell's margin and reach on
// every side, the distance along the ground less a metre
inline bool tightOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_TIGHT");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_BLADE_TEX=0: plain grass blades skip the PBR blade atlas (albedo/normal/ORM) and fall back to
// purely procedural shading (reports/render-features/2026-12-06-grass-pbr-flora)
inline bool bladeTexOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_BLADE_TEX");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_FLORA_3D=0: wildflowers & meadow forbs fall back to procedural 2D SDF cards instead of
// 3D crossed curved bouquets mapped to the Blender Cycles-baked PBR flora atlas.
inline bool flora3dOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_FLORA_3D");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_CLUMP_FOLD=0: disable GPU 3x/2x multi-blade clump folding in the near 0..14 m meadow ring
// (reports/render-features/2026-12-06-grass-lush-sea)
inline bool clumpFoldOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_CLUMP_FOLD");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_VELVET_GROUND=0: disable near chlorophyll turf bounce and 2D wind-wave velvet sheen on far hills
inline bool velvetGroundOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_VELVET_GROUND");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_FLORA_MESH=0: disable true 3D volumetric flora meshes (flowers, ferns, cattails) in the near ring
// (reports/render-features/2026-12-07-volumetric-plants)
inline bool floraMeshOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_FLORA_MESH");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_VBLADE=0: flatten physical 3D V-trough cross-section on macro grass blades back to 2D ribbons
inline bool vBladeOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_VBLADE");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_CARPET=0: disable the near volumetric carpet slices under the meadow's grass (grass_layers.glsl)
inline bool carpetOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_CARPET");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_FINE=0: the short sward keeps its broad blades where the record asks for fine ones
inline bool fineOff() {
  static const bool value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_FINE");
    return e!=nullptr && e[0]=='0' && e[1]=='\0';
    }();
  return value;
  }

// OPENGOTHIC_GRASS_BROAD=<0..100>: this many of a hundred of the short sward's broad blades stand among the fine
// ones, whatever the record's `broad` says. -1 without
inline int32_t forcedBroad() {
  static const int32_t value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_BROAD");
    if(e==nullptr || *e=='\0')
      return int32_t(-1);
    const long v = std::strtol(e,nullptr,10);
    return int32_t(v<0 ? 0 : (v>100 ? 100 : v));
    }();
  return value;
  }

// OPENGOTHIC_GRASS_PATCH=<0..65535>: every tuft takes this number for the patches' noise, so the whole meadow is
// short grass or tall. The blades only: the ground's shader keeps the real patches. -1 without
inline int32_t forcedPatch() {
  static const int32_t value = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_PATCH");
    if(e==nullptr || *e=='\0')
      return int32_t(-1);
    const long v = std::strtol(e,nullptr,10);
    return int32_t(v<0 ? 0 : (v>65535 ? 65535 : v));
    }();
  return value;
  }

constexpr uint8_t MaxSegments = 4;

// OPENGOTHIC_GRASS_LINKS sets the three distances in cm where broad blades lose a link.
inline uint8_t broadLinks(float dist) {
  static constexpr std::array<uint32_t, MaxSegments-1> defaults = {800, 1200, 2400};
  static const auto thresholds = [] {
    const char* e = std::getenv("OPENGOTHIC_GRASS_LINKS");
    if(e==nullptr)
      return defaults;
    const char* end = e+std::strlen(e);
    auto parsed = defaults;
    for(size_t i=0; i<parsed.size(); ++i) {
      const auto [next, error] = std::from_chars(e,end,parsed[i]);
      const char separator = i+1==parsed.size() ? '\0' : ',';
      if(error!=std::errc{} || *next!=separator || (i>0 && parsed[i]<=parsed[i-1])) {
        Tempest::Log::e("Invalid OPENGOTHIC_GRASS_LINKS. Expected three increasing distances in cm. Using defaults.");
        return defaults;
        }
      e = next+1;
      }
    return parsed;
    }();
  uint8_t links = MaxSegments;
  for(uint32_t to:thresholds)
    if(dist>=float(to))
      --links;
  return links;
  }

}
