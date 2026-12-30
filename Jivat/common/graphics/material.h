#pragma once

#include <Tempest/Texture2d>

#include <array>

#include "asset/material.h"
#include "asset/worldtypes.h"
#include "records/definitions.h"
#include "graphics/displacementparams.h"
#include "graphics/foliagewindparams.h"
#include "graphics/grass/grassground.h"
#include "graphics/grass/grassmaterial.h"
#include "graphics/grass/grasstrack.h"
#include "graphics/parallax.h"
#include "graphics/skinwrinkleparams.h"
#include "graphics/waterfallkind.h"
#include "graphics/windowglow.h"
#include "graphics/watermaterialparams.h"

class Material final {
  public:
    Material()=default;
    Material(const asset::Material& m, bool enableAlphaTest, bool requireAlphaTest = false);
    Material(const asset::VisualDecal& decal);
    Material(const Def::ParticleEffect &src);

    enum AlphaFunc:uint8_t {
      Solid,
      AlphaTest,
      Water,
      Ghost,
      Multiply,
      Multiply2,
      Transparent,
      AdditiveLight,
      Waterfall,
      };

    // "two_sided" of a record: an object's mesh is drawn, casts its shadow and is seen by rays from both sides
    // (reports/engine/2026-11-16-modern-trees/two-sided.md). Same: the side away from the winding is lit by the
    // vertex normal as it is, as the second copy of a card listed twice was; Flip: by the normal turned to the eye
    enum class TwoSided : uint8_t {
      Off,
      Same,
      Flip,
      };

    enum class Antitile : uint8_t {
      Off,
      Offset,
      Rotate,
      };

    // materials.json "fringe": a second layer (grass) over a projected material, where the mesh's v says it is
    // (material_projection.glsl). Its maps by world position at their own tile; height in the ORM's blue
    struct Fringe final {
      const Tempest::Texture2d* albedo = nullptr;
      const Tempest::Texture2d* normal = nullptr;
      const Tempest::Texture2d* orm    = nullptr;
      float tile      = 0;        // metres per repeat; 0: no layer
      float top[2]    = {0, 0};   // shares of v from the top edge (v=0): solid to [0], tufts end at [1]
      float bottom[2] = {0, 0};   // the same from the foot (v=1)
      bool  operator==(const Fringe&) const = default;
      bool  present() const { return tile>0 && albedo!=nullptr && normal!=nullptr && orm!=nullptr; }
      };

    // materials.json "ground" of a texture with `grass`: the meadow's two layers by world position (grass/
    // grassground.h, shader/grass/grass_layers.glsl); "verge" of the ground beside it: the same maps and numbers of
    // the grass it is the verge of, and that grass's packed record
    // "ground.border": the earth of the meadow's notches by a road; "track" of a road (grass/grasstrack.h,
    // shader/grass/grass_track.glsl): its crust and loose earth by world position, the ribbon's three maps (tint,
    // normal, mask) in the mesh's uv
    struct Layers final {
      using Maps = std::array<const Tempest::Texture2d*,3>;
      const Tempest::Texture2d* sward[3] = {}; // albedo, normal, ORM with the height in its blue
      const Tempest::Texture2d* earth[3] = {};
      Maps                      border = {};
      Maps                      crust  = {}, loose = {}, ribbon = {};
      std::array<const Tempest::Texture2d*,Grass::MaxCarpetSlices> carpetAlbedo = {};
      std::array<const Tempest::Texture2d*,Grass::MaxCarpetSlices> carpetNormal = {};
      uint8_t                   carpetCount = 0;
      Grass::Ground             ground;
      Grass::Verge              verge;
      Grass::Track              track;
      float                     borderTile = 0.f; // metres per repeat; 0: the meadow's own earth at the border
      uint32_t                  grassBits = 0;
      bool  operator==(const Layers&) const = default;
      bool  present() const {
        return ground.on && sward[0]!=nullptr && sward[1]!=nullptr && sward[2]!=nullptr &&
               earth[0]!=nullptr && earth[1]!=nullptr && earth[2]!=nullptr;
        }
      bool  hasBorder() const { return borderTile>0.f && all(border); }
      bool  hasTrack() const { return track.on && all(crust) && all(loose) && all(ribbon); }
      bool  hasCarpet() const {
        if(!ground.carpet.on || carpetCount<2 || carpetCount>Grass::MaxCarpetSlices)
          return false;
        for(uint8_t i=0; i<carpetCount; ++i)
          if(carpetAlbedo[i]==nullptr || carpetNormal[i]==nullptr)
            return false;
        return true;
        }
      static bool all(const Maps& m) { return m[0]!=nullptr && m[1]!=nullptr && m[2]!=nullptr; }
      };

    // materials.json "wrinkle": dynamic facial wrinkle normal/cavity layer driven by FaceRig::wrinkleWeights()
    // (reports/render-features/2026-12-01-skin-wrinkles/README.md, shader/materials/skin_wrinkle.glsl).
    struct Wrinkle final {
      const Tempest::Texture2d* mask   = nullptr; // RGBA zone mask (linear UNORM: R/G/B/A -> wrinkleWeights.xyzw)
      const Tempest::Texture2d* normal = nullptr; // tangent-space wrinkle normal map (DXT5nm)
      const Tempest::Texture2d* orm    = nullptr; // optional crease AO (R) and wrinkle roughness (G)
      SkinWrinkle::Params       params;
      bool  operator==(const Wrinkle&) const = default;
      bool  present() const { return params.on && mask!=nullptr && normal!=nullptr; }
      };

    // materials.json "detail_normal": tiled micro-detail normal map blended over the base normal via RNM
    // before specular AA (BK2_DETAIL_NORMAL; shares fringeTex bindless slot).
    struct DetailNormal final {
      const Tempest::Texture2d* normal   = nullptr; // tangent-space tileable detail normal map (DXT5nm)
      float                     scale    = 8.f;     // UV repeat multiplier (> 0)
      float                     strength = 0.f;     // blend strength in (0..2]
      bool  operator==(const DetailNormal&) const = default;
      bool  present() const { return normal!=nullptr && scale>0.f && strength>0.f; }
      };

    // materials.json "displacement": Nanite geometric displacement (docs/nanite-geometry-plan.md Phase 3).
    // Height lives in ORM.a (DXT5), ORM.r (AO), or a dedicated linear height texture (reuses fringeTex ORM slot).
    struct DisplacementMap final {
      const Tempest::Texture2d* height = nullptr; // optional dedicated height texture (Source::HeightMap)
      Displacement::Params      params;
      bool  operator==(const DisplacementMap&) const = default;
      bool  enabled() const {
        return params.enabled() && (params.source!=Displacement::Source::HeightMap || height!=nullptr);
        }
      float maxAbsCm() const { return enabled() ? params.maxAbsCm() : 0.f; }
      };

    const Tempest::Texture2d* tex=nullptr;
    const Tempest::Texture2d* normal=nullptr;
    const Tempest::Texture2d* orm=nullptr;
    const Tempest::Texture2d* waterVat=nullptr;
    float                     uvScale          = 1.f;
    float                     antitileCell     = 1.f;
    Antitile                  antitile         = Antitile::Off;
    float                     projectionTile   = 0;  // metres per repeat by world position (materials.json); 0: mesh UV
    Fringe                    fringe;                // only with projection
    bool                     materialMaps     = false;
    std::vector<const Tempest::Texture2d*> frames;
    AlphaFunc                 alpha            = AlphaTest;
    float                     alphaWeight      = 1;
    Tempest::Point            texAniMapDirPeriod;
    uint64_t                  texAniFPSInv     = 1;
    bool                      isGhost          = false;
    float                     waveMaxAmplitude = 0;
    float                     turbidity        = 0;
    float                     turbidityDepth   = 0;
    float                     emissive         = 0;  // own glow, 0..1 of EmissiveMeshPeak (materials.json)
    uint8_t                   emberAuto        = 0;  // HearthFire::EmberStyle: automatic breathing coal/ember bed (0: off)
    bool                      hair             = false; // hair cards (materials.json): BK_HAIR
    bool                      strand           = false; // strands as ribbons (materials.json): BK_STRAND
    bool                      eye              = false; // an eyeball (materials.json): BK_EYE
    bool                      skin             = false; // human skin (materials.json or HUM_HEAD_/HUM_BODY_NAKED): BK_SSS
    Wrinkle                   wrinkle;                 // dynamic skin wrinkle maps (materials.json): BK_WRINKLE
    DetailNormal              detailNormal;            // tiled micro-detail normal (materials.json): BK2_DETAIL_NORMAL
    float                     sheen            = 0.f;  // Charlie fabric sheen strength [0..1] (materials.json): BK2_SHEEN
    FoliageWind::Params       foliage;                 // leaves in the wind (materials.json): BK_FOLIAGE
    TwoSided                  twoSided         = TwoSided::Off; // both sides (materials.json): BK_TWO_SIDED, BK_TWO_SIDED_FLIP
    Grass::Params             grass;                   // a ground that grows grass (materials.json): BK_GRASS
    Layers                    layers;                  // its own two layers, or a verge's (materials.json): BK_GROUND, BK_VERGE
    WindowGlow::Params        window;                  // the glow is a window's (materials.json): BK_WINDOW
    WaterMaterial::Params     water;                   // "water": water/waterfall v2 params (graphics/watermaterialparams.h)
    Parallax::Params          parallax;                // height-map POM (materials.json): BK_PARALLAX, step D4
    DisplacementMap           displacement;            // Nanite geometric displacement (materials.json): BK2_DISPLACEMENT, Phase 3
    uint16_t                  reliefKey        = 0;    // shared height field of a projected landscape material
    uint32_t                  landscapeMeta    = 0;    // packed LandscapeBlend::packMeta (landscape opaque natural surfaces only)
    Waterfalls::Kind          waterfallKind    = Waterfalls::Kind::None;
    uint8_t                   aquaticFlora     = 0;     // AquaticFlora::Class packed in Bucket::extraFlags (bits 1..3)
    float                     envMapping       = 0;

    bool operator == (const Material& other) const;

    bool isSolid() const;
    void setAlbedo(const Tempest::Texture2d* texture);

    bool hasMaterialMaps()       const { return materialMaps; }
    bool hasProjection()         const { return materialMaps && projectionTile>0; }
    // repeats per cm the shader projects by world position (BK_PROJECTION, opaque only); 0: by the mesh UV
    float projectionUvScale()    const;
    Material forMovable() const;
    // the layer drawn over the projection (BK_FRINGE): it needs the projection and all three of its maps
    bool hasFringe()             const { return projectionUvScale()>0 && fringe.present(); }
    // dynamic facial wrinkle maps (BK_WRINKLE): skin only, shares fringeTex bindless slot (mutually exclusive with projection/grass/layers)
    bool hasWrinkle()            const {
      return materialMaps && skin && !hair && !eye && !strand && projectionTile<=0 &&
             !grass.on && !layers.present() && !layers.hasTrack() && wrinkle.present();
      }
    // tiled micro-detail normal (BK2_DETAIL_NORMAL): shares fringeTex slot (mutually exclusive with projection/grass/layers/wrinkle)
    bool hasDetailNormal()       const {
      return materialMaps && !hair && !eye && !strand && projectionTile<=0 &&
             !grass.on && !layers.present() && !layers.hasTrack() && !hasWrinkle() && detailNormal.present();
      }
    // UV units per metre the shader samples at, from the mesh's (TexelDensity): uv*uvScale, or by world position;
    // a morph mesh is drawn by its UV
    float textureUvPerMetre(float meshUvPerMetre, bool morph = false) const;
    bool hasFrameAnimation()     const { return !frames.empty() && texAniFPSInv!=0;    }
    bool hasUvAnimation()        const { return texAniMapDirPeriod!=Tempest::Point(0); }
    // the weight of the TAA reactive mask of a translucent mesh (graphics plan 1v): 1 when its texture changes by
    // itself (frames or scrolling UV: waterfalls, a barrier, a mesh flame), 0 for still glass and cobwebs
    float taaReactive()          const { return alpha==Waterfall || hasFrameAnimation() || hasUvAnimation() || waterfallKind!=Waterfalls::Kind::None ? 1.f : 0.f; }
    bool isWaterfallBody()       const { return waterfallKind==Waterfalls::Kind::Body; }
    bool isWaterfallFoam()       const { return waterfallKind==Waterfalls::Kind::HitSurface || waterfallKind==Waterfalls::Kind::StoneSplash; }
    // Conservative world-space radial padding (cm) for Water V2 vertex motion (VAT + procedural surges / plunge boil).
    float maxWaterDisplacementCm() const {
      if(!water.on)
        return 0.f;
      if(alpha==Waterfall)
        return (waterVat!=nullptr ? 1.74f*water.vatScaleCm : 0.f) + 58.f*water.waveScale;
      if(alpha==Water)
        return std::max(0.f, water.boilHeightCm) + 25.f*water.waveScale;
      return 0.f;
      }
    bool isTesselated()          const { return isTesselated(alpha);                   }
    bool isForwardShading()      const { return isForwardShading(alpha);               }
    bool isSceneInfoRequired()   const { return isSceneInfoRequired(alpha);            }
    bool isShadowmapRequired()   const { return isShadowmapRequired(alpha);            }
    bool isTextureInShadowPass() const { return isTextureInShadowPass(alpha);          }
    bool isAlphaTestRequired()   const { return alphaTestRequired;                     } // explicit GLB MASK
    bool isFogRequired()         const { return isFogRequired(alpha);                  }

    static bool isTesselated(AlphaFunc alpha);
    static bool isForwardShading(AlphaFunc alpha);
    static bool isSceneInfoRequired(AlphaFunc alpha);
    static bool isShadowmapRequired(AlphaFunc alpha);
    static bool isTextureInShadowPass(AlphaFunc alpha);
    static bool isFogRequired(AlphaFunc alpha);

  private:
    friend struct AssetDigest;
    bool             alphaTestEnabled = false;
    // An explicit GLB MASK must survive DXT1's one-bit transparency and later
    // albedo changes; native materials retain their format-based heuristics.
    bool             alphaTestRequired = false;
    asset::AlphaFunction sourceAlphaFunc = asset::AlphaFunction::NONE;
    asset::MaterialGroup sourceMaterialGroup = asset::MaterialGroup::UNDEFINED;
    uint8_t          sourceColorAlpha = 255;
    // Keep explicit alpha overrides separate from texture-derived classification.
    AlphaFunc        classifiedAlpha = AlphaTest;

    static AlphaFunc loadAlphaFunc(asset::AlphaFunction zenAlpha, asset::MaterialGroup matGroup,
                                   uint8_t alpha, const Tempest::Texture2d* tex, bool enableAlphaTest,
                                   bool requireAlphaTest = false);
    void             loadFrames(const asset::Material& m);
    void             loadFrames(const std::string_view fr, float fps);
  };

