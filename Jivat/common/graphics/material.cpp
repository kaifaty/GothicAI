#include "material.h"
#include "graphics/waterfalls.h"
#include "graphics/aquaticflora.h"
#include "graphics/eyeshader.h"
#include "graphics/foliageauto.h"
#include "graphics/hearthfire.h"
#include "graphics/riverflow.h"
#include "graphics/skinsss.h"
#include "graphics/watermaterial.h"
#include "graphics/windowauto.h"

#include "utils/parser.h"
#include "resources.h"

#include <algorithm>
#include <cmath>

using namespace Tempest;

static Tempest::Color toColor(asset::Color v) {
  Tempest::Color c(float(v.r)/255.f, float(v.g)/255.f, float(v.b)/255.f, float(v.a)/255.f);
  return c;
  }

Material::Material(const asset::Material& m, bool enableAlphaTest, bool requireAlphaTest)
  :alphaTestEnabled(enableAlphaTest), alphaTestRequired(enableAlphaTest && requireAlphaTest),
   sourceAlphaFunc(m.alpha_func),
   sourceMaterialGroup(m.group), sourceColorAlpha(m.color.a) {
  loadFrames(m);

  Resources::MaterialMaps maps;
  bool mapsChecked=false;
  const bool waterV2       = WaterMaterial::enabled();
  const bool hasWaterEntry = waterV2 && Resources::hasWaterMaterial(m.texture);
  // Water reads its maps too: our pot water has an albedo and a turbidity of its own; with waterV2, entries with
  // a `water` section load even when the base material carries UV/frame animation or wave_mode.
  if(hasWaterEntry ||
     (!hasFrameAnimation() &&
      m.wave_mode==asset::WaveMode::NONE &&
      (m.texture_anim_map_mode==asset::AnimationMapping::NONE ||
       (m.texture_anim_map_dir.x==0.f && m.texture_anim_map_dir.y==0.f)))) {
    maps = Resources::loadMaterialMaps(m.texture);
    mapsChecked=true;
    // Our colour also determines alpha classification; consulting the original
    // texture format here would open an asset that this record replaces.
    if(maps.hasAlbedo) {
      tex = Resources::loadMaterialAlbedo(m.texture,maps);
      }
    }
  if(tex==nullptr)
    tex = Resources::loadTexture(m.texture,false,false);
  if(tex==nullptr) {
    if(!m.texture.empty()) {
      tex = Resources::loadDefaultTexture();
      } else {
      tex = Resources::loadTexture(toColor(m.color));
      alphaTestEnabled &= (m.color.a!=255);
      }
    }

  alpha = loadAlphaFunc(sourceAlphaFunc,sourceMaterialGroup,sourceColorAlpha,tex,alphaTestEnabled,alphaTestRequired);
  classifiedAlpha = alpha;
  if(waterV2 && maps.water.on) {
    water = maps.water;
    if(water.kind==WaterMaterial::Kind::Waterfall) {
      alpha = Waterfall;
      } else if(m.group==asset::MaterialGroup::WATER) {
      alpha = Water;
      }
    } else {
    waterfallKind = Waterfalls::classify(m.name, m.texture);
    if(waterfallKind==Waterfalls::Kind::Body) {
      // Render waterfall curtains through the forward translucent PBR pass (refraction, soft edges, VSM shadow & mist)
      // instead of opaque solid cards or horizontal ocean Gerstner waves.
      alpha = Transparent;
      } else if(alpha==Water && m.name=="OWODWFALL_WATERFALL_01") {
      if(waterV2) {
        alpha = Waterfall;
        water = WaterMaterial::defaultWaterfall();
        } else {
        // NOTE: waterfall heuristics (JIVAT_WATER_V2=0)
        alpha = Solid;
        }
      }
    }
  if(isSolid() && alpha!=Water && waterfallKind==Waterfalls::Kind::None)
    aquaticFlora = uint8_t(AquaticFlora::classify(m.name, m.texture));

  if(m.texture_anim_map_mode!=asset::AnimationMapping::NONE && tex!=nullptr) {
    auto texAniMapDir = m.texture_anim_map_dir;
    if(texAniMapDir.x!=0.f)
      texAniMapDirPeriod.x = int(1.f/texAniMapDir.x);
    if(texAniMapDir.y!=0.f)
      texAniMapDirPeriod.y = int(1.f/texAniMapDir.y);
    }

  if(m.wave_mode!=asset::WaveMode::NONE)
    waveMaxAmplitude = m.wave_max_amplitude;
  if(alpha==Water || alpha==Waterfall) {
    turbidity      = maps.turbidity;
    turbidityDepth = maps.turbidityDepth;
    if(water.on) {
      normal       = maps.normal;
      orm          = maps.waterFlow!=nullptr ? maps.waterFlow : maps.orm;
      waterVat     = maps.waterVat;
      uvScale      = maps.scale;
      materialMaps = maps.present || normal!=nullptr || orm!=nullptr || waterVat!=nullptr;
      }
    }

  if(m.environment_mapping!=0)
    ; // envMapping = m.environment_mapping_strength;

  if(isSolid() && m.group!=asset::MaterialGroup::WATER &&
     !hasFrameAnimation() && !hasUvAnimation() && m.wave_mode==asset::WaveMode::NONE) {
    if(!mapsChecked)
      maps = Resources::loadMaterialMaps(m.texture);
    // Projection by world position is for opaque surfaces: a texture with alpha (anything but DXT1) rejects the record
    // whole, whatever the zen material using it, and the material takes the original texture as if there were none
    if(maps.projectionTile>0 && tex!=nullptr && Resources::textureFormat(tex)!=Tempest::TextureFormat::DXT1) {
      Resources::rejectMaterialMaps(m.texture,"projection on an alpha-tested texture");
      maps = {};
      tex  = Resources::loadTexture(m.texture,false,false);
      if(tex==nullptr)
        tex = Resources::loadDefaultTexture();
      alpha = loadAlphaFunc(sourceAlphaFunc,sourceMaterialGroup,sourceColorAlpha,tex,alphaTestEnabled,alphaTestRequired);
      classifiedAlpha = alpha;
      }
    normal  = maps.normal;
    orm     = maps.orm;
    uvScale = maps.scale;
    antitileCell = maps.antitileCell;
    antitile = maps.antitile;
    projectionTile = maps.projectionTile;
    fringe = maps.fringe;
    emissive = maps.orm!=nullptr ? maps.emissive : 0.f;
    hair = maps.hair || maps.strand;
    strand = maps.strand;
    eye = maps.eye;
    skin = (maps.skin || SkinSss::isGothicSkinTexture(m.texture)) && !hair && !eye;
    wrinkle = skin ? maps.wrinkle : Wrinkle();
    detailNormal = (!hair && !eye && !strand && projectionTile<=0.f && !maps.grass.on &&
                    !maps.layers.present() && !maps.layers.hasTrack() && !wrinkle.present())
                     ? maps.detailNormal : DetailNormal();
    sheen = (!hair && !eye && !skin && !maps.foliage.on && !maps.window.on && emissive<=0.f && !maps.grass.on)
              ? maps.sheen : 0.f;
    foliage = maps.foliage;
    twoSided = maps.twoSided;
    grass = maps.grass;
    layers = maps.layers;
    window = emissive>0.f ? maps.window : WindowGlow::Params();
    if(!foliage.on && !hair && !eye && !skin && sheen<=0.f && !grass.on && !window.on && alpha!=Water)
      foliage = FoliageAuto::autoParams(m.name, m.texture);
    if(!window.on && !foliage.on && !hair && !eye && !skin && sheen<=0.f && !grass.on && alpha!=Water &&
       emissive<=0.f && antitile==Material::Antitile::Off && projectionTile<=0.f)
      WindowAuto::autoParams(m.name, m.texture, window, emissive);
    if(!window.on && !foliage.on && !hair && !eye && !skin && sheen<=0.f && !grass.on && alpha!=Water &&
       emissive<=0.f && antitile==Material::Antitile::Off && projectionTile<=0.f)
      HearthFire::autoEmberParams(m.name, m.texture, emberAuto, emissive, false);
    parallax = (maps.orm!=nullptr && !hair && !eye && !skin && maps.antitile==Material::Antitile::Off &&
                maps.projectionTile<=0.f && (maps.parallax.source!=Parallax::Source::Alpha || emissive<=0.f))
                   ? maps.parallax : Parallax::Params();
    displacement = (!hair && !eye && !strand && !skin && maps.antitile==Material::Antitile::Off &&
                    (projectionTile<=0.f || (alpha==Solid && !foliage.on)) &&
                    !maps.foliage.on && !maps.grass.on &&
                    !maps.layers.present() && !maps.layers.hasTrack() &&
                    (maps.displacement.params.source==Displacement::Source::HeightMap
                       ? (maps.displacement.height!=nullptr && !wrinkle.present() && !detailNormal.present())
                       : (maps.orm!=nullptr &&
                          (maps.displacement.params.source!=Displacement::Source::OrmAlpha || emissive<=0.f))))
                     ? maps.displacement : DisplacementMap();
    // JIVAT_EYE_SHADER=0: the eye as before the eye shader, Lambert of its colour; its roughness map is the
    // eye shader's
    if(eye && !eyeShaderEnabled())
      orm = nullptr;
    materialMaps = maps.present;
    }
  if(isSolid() && alpha!=Water && emissive<=0.f && emberAuto==0u && (hasFrameAnimation() || hasUvAnimation()))
    HearthFire::autoEmberParams(m.name, m.texture, emberAuto, emissive, true);
  }

Material::Material(const asset::VisualDecal& decal)
  :alphaTestEnabled(true), sourceAlphaFunc(static_cast<asset::AlphaFunction>(decal.alpha_func)), sourceColorAlpha(decal.alpha_weight) {
  tex = Resources::loadTexture(decal.name,false,false);
  if(tex==nullptr && !decal.name.empty())
    tex = Resources::loadDefaultTexture();
  loadFrames(decal.name, decal.texture_anim_fps);

  alpha        = loadAlphaFunc(sourceAlphaFunc, sourceMaterialGroup, sourceColorAlpha, tex, alphaTestEnabled);
  classifiedAlpha = alpha;
  waterfallKind = Waterfalls::classify(decal.name, decal.name);
  alphaWeight  = float(decal.alpha_weight)/255.f;
  }

Material::Material(const Def::ParticleEffect& src) {
  // content/materials first, as for a mesh: an own particle texture comes with the content
  tex = Resources::loadMaterialAlbedo(src.vis_name_s);
  loadFrames(src.vis_name_s, src.vis_tex_ani_fps);
  if(!hasFrameAnimation()) {
    const auto maps = Resources::loadMaterialMaps(src.vis_name_s);
    if(maps.normal!=nullptr && maps.orm!=nullptr) {
      normal       = maps.normal;
      orm          = maps.orm;
      materialMaps = true;
      }
    }

  //TODO: visTexAniIsLooping
  alpha = Parser::loadAlpha(src.vis_alpha_func_s);
  }

bool Material::operator ==(const Material& other) const {
  return tex==other.tex &&
         normal==other.normal &&
         orm==other.orm &&
         waterVat==other.waterVat &&
         uvScale==other.uvScale &&
         antitileCell==other.antitileCell &&
         antitile==other.antitile &&
         projectionTile==other.projectionTile &&
         fringe==other.fringe &&
         materialMaps==other.materialMaps &&
         frames==other.frames &&
         alpha==other.alpha &&
         alphaTestEnabled==other.alphaTestEnabled &&
         alphaTestRequired==other.alphaTestRequired &&
         sourceAlphaFunc==other.sourceAlphaFunc &&
         sourceMaterialGroup==other.sourceMaterialGroup &&
         sourceColorAlpha==other.sourceColorAlpha &&
         classifiedAlpha==other.classifiedAlpha &&
         alphaWeight==other.alphaWeight &&
         texAniMapDirPeriod==other.texAniMapDirPeriod &&
         texAniFPSInv==other.texAniFPSInv &&
         isGhost==other.isGhost &&
         waveMaxAmplitude==other.waveMaxAmplitude &&
         turbidity==other.turbidity &&
         turbidityDepth==other.turbidityDepth &&
         emissive==other.emissive &&
         emberAuto==other.emberAuto &&
         hair==other.hair &&
         strand==other.strand &&
         eye==other.eye &&
         skin==other.skin &&
         wrinkle==other.wrinkle &&
         detailNormal==other.detailNormal &&
         sheen==other.sheen &&
         parallax==other.parallax &&
         displacement==other.displacement &&
         reliefKey==other.reliefKey && landscapeMeta==other.landscapeMeta &&
         waterfallKind==other.waterfallKind &&
         aquaticFlora==other.aquaticFlora &&
         foliage==other.foliage &&
         twoSided==other.twoSided &&
         grass==other.grass &&
         layers==other.layers &&
         window==other.window &&
         water==other.water &&
         envMapping==other.envMapping;
  }

Material Material::forMovable() const {
  Material local = *this;
  if(hasProjection()) {
    // Projected height has no corresponding UV height field on a moving copy.
    local.projectionTile = 0.f;
    local.fringe = {};
    local.displacement = {};
    }
  return local;
  }

float Material::projectionUvScale() const {
  return hasProjection() && alpha==Solid ? 1.f/(projectionTile*100.f) : 0.f;
  }

float Material::textureUvPerMetre(float meshUvPerMetre, bool morph) const {
  if(meshUvPerMetre<=0)
    return meshUvPerMetre; // no usable triangle: the whole chain, as without a material
  // by world position the density is the same on every face: one repeat per projectionTile metres
  if(const float k = projectionUvScale(); k>0 && !morph)
    return k*100.f;
  const float density = meshUvPerMetre*std::abs(uvScale);
  // the ground's two layers lie by world position, a repeat per tile: their maps are asked with the ground's own
  // texture, so no coarser than the finer of the two needs
  float tile = 1e9f;
  if(layers.present())
    tile = std::min(layers.ground.swardTile,layers.ground.earthTile);
  if(layers.hasBorder())
    tile = std::min(tile,layers.borderTile);
  if(layers.hasTrack())
    tile = std::min({tile,layers.track.crustTile,layers.track.looseTile});
  if(tile<1e9f && !morph)
    return std::max(density, 1.f/tile);
  return density;
  }

bool Material::isSolid() const {
  return !isGhost && (alpha==Material::Solid || alpha==Material::AlphaTest);
  }

void Material::setAlbedo(const Tempest::Texture2d* texture) {
  tex = texture;
  if(alpha==classifiedAlpha) {
    alpha = loadAlphaFunc(sourceAlphaFunc,sourceMaterialGroup,sourceColorAlpha,tex,alphaTestEnabled,alphaTestRequired);
    classifiedAlpha = alpha;
    }
  }

bool Material::isForwardShading(AlphaFunc alpha) {
  return alpha!=Material::Solid && alpha!=Material::AlphaTest && alpha!=Material::Ghost;
  }

bool Material::isSceneInfoRequired(AlphaFunc alpha) {
  return alpha==Material::Water || alpha==Material::Waterfall || alpha==Material::Ghost;
  }

bool Material::isShadowmapRequired(AlphaFunc alpha) {
  // Water samples the sun's shadow for a turbid surface (pot water).
  return isForwardShading(alpha) &&
         alpha!=Material::AdditiveLight && alpha!=Material::Multiply && alpha!=Material::Multiply2;
  }

bool Material::isTextureInShadowPass(AlphaFunc alpha) {
  return (alpha==Material::AlphaTest);
  }

bool Material::isFogRequired(AlphaFunc alpha) {
  // drawn after the fog pass: they take the fog of their own depth.
  // Multiply stays under the fog pass: blending can't add the haze in front of it.
  return alpha==Material::Transparent || alpha==Material::AdditiveLight ||
         alpha==Material::Ghost || alpha==Material::Waterfall;
  }

bool Material::isTesselated(AlphaFunc alpha) {
  // if(alpha!=Material::Water)
  //   return false;
  // return waveMaxAmplitude!=0.f;
  return (alpha==Material::Water);
  }

Material::AlphaFunc Material::loadAlphaFunc(asset::AlphaFunction zenAlpha,
                                            asset::MaterialGroup matGroup,
                                            uint8_t clrAlpha,
                                            const Tempest::Texture2d* tex,
                                            bool enableAlphaTest, bool requireAlphaTest) {
  Material::AlphaFunc alpha = Material::AlphaFunc::AlphaTest;
  switch(zenAlpha) {
    case asset::AlphaFunction::BLEND:
      alpha = Material::AlphaFunc::Transparent;
      break;
    case asset::AlphaFunction::ADD:
      alpha = Material::AlphaFunc::AdditiveLight;
      break;
    case asset::AlphaFunction::SUBTRACT:
      // FIXME: no such materials in game found
      alpha = Material::AlphaFunc::AdditiveLight;
      break;
    case asset::AlphaFunction::MULTIPLY:
      alpha = Material::AlphaFunc::Multiply;
      break;
    case asset::AlphaFunction::MULTIPLY_ALT:
      alpha = Material::AlphaFunc::Multiply2;
      break;
    case asset::AlphaFunction::DEFAULT:
    case asset::AlphaFunction::NONE:
      alpha = Material::AlphaFunc::AlphaTest;
      break;
    }

  if(matGroup == asset::MaterialGroup::WATER)
    alpha = Material::AlphaFunc::Water;

  if(clrAlpha!=255 && alpha==Material::AlphaFunc::Solid) {
    alpha = Material::AlphaFunc::Transparent;
    }

  if((alpha==Material::AlphaFunc::AlphaTest && !requireAlphaTest) || alpha==Material::AlphaFunc::Transparent) {
    if(tex!=nullptr && Resources::textureFormat(tex)==Tempest::TextureFormat::DXT1 && clrAlpha==255) {
      alpha = Material::AlphaFunc::Solid;
      }
    }

  if(alpha==Material::AlphaFunc::AlphaTest || alpha==Material::AlphaFunc::AdditiveLight) {
    // castle wall in G1 (OW_DIRTDECAL.TGA) has alpha==0, set it to mul for now
    // if(clrAlpha==0) {
    //   alpha = Material::AlphaFunc::Multiply;
    //   }
    }

  if(alpha == Material::AlphaFunc::AlphaTest && !enableAlphaTest) {
    alpha = Material::AlphaFunc::Solid;
    }
  return alpha;
  }

void Material::loadFrames(const asset::Material& m) {
  loadFrames(m.texture, m.texture_anim_fps);
  }

void Material::loadFrames(const std::string_view fr, float fps) {
  frames = Resources::loadTextureAnim(fr,false);
  if(frames.empty())
    return;
  if(fps > 0)
    texAniFPSInv = uint64_t(1000.0f / fps); else
    texAniFPSInv = 1000/std::max<size_t>(frames.size(),1);
  }
