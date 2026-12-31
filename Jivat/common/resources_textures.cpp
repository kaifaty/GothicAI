#include "resources.h"
#include "resources_texturereload_internal.h"
#include "loadprobe.h"
#include "frameprofile.h"
#include "contentcensus.h"
#include "texturelevels.h"
#include "graphics/grass/grassground.h"
#include "graphics/grass/grassparams.h"
#include "graphics/grass/grasstrack.h"
#include "graphics/material.h"
#include "graphics/displacement.h"
#include "graphics/foliagebush.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/skinwrinkle.h"
#include "graphics/watermaterial.h"
#include "utils/fileext.h"
#include "utils/string_frm.h"
#include "utils/userhome.h"
#include "world/chunkresidency.h"

#include <Tempest/Color>
#include <Tempest/Device>
#include <Tempest/File>
#include <Tempest/Log>
#include <Tempest/Pixmap>

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <rapidjson/document.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

using namespace Tempest;

namespace {
thread_local bool loadingTextureTail = false;
}

Tempest::Texture2d* Resources::implLoadTexture(std::string_view cname, bool forceMips, bool pinned) {
  if(isHeadless() || cname.empty())
    return nullptr;

  std::string name(cname);
  if(auto it=texCache.find(name); it!=texCache.end()) {
    if(auto entry=textureRecords.find(it->second.get()); entry!=textureRecords.end() && pinned && !entry->second.pinned) {
      auto& record=entry->second;
      unqueueTexture(record);
      record.pinned=true;
      if(record.tail()) {
        LoadProbe::Vobs::Scope probe("texture_load");
        LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Texture);
        auto full=decodeBaseTexture(record.source,record.mipmaps);
        auto replacement=dev->texture(full.pixmap,full.useMipmap);
        if(record.resident)
          retireTexture(std::move(*record.texture));
        *record.texture=std::move(replacement);
        record.resident=true;
        record.firstMip=0;
        record.bytes=LoadProbe::textureBytes(*record.texture);
        notifyTextureChanged(record);
        ++texturesPromoted;
        }
      queueTexture(record);
      }
    return it->second.get();
    }

  LoadProbe::Vobs::Scope probe("texture_load");
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Texture);
  const auto probeT = LoadProbe::now();
  TextureData data;
  Texture2d tex;
  try {
    data=implDecodeTexture(cname,forceMips,textureLoadSkip(pinned));
    if(!data.pixmap.isEmpty()) {
      LoadProbe::Publication::Scope upload(&LoadProbe::Publication::textureUpload);
      tex=device().texture(data.pixmap,data.useMipmap);
      }
    }
  catch(const std::exception& error) {
    Log::e("textures: unable to upload \"",cname,"\": ",error.what());
    }
  LoadProbe::countTexture(tex,probeT);
  if(!tex.isEmpty()) {
    auto t = std::make_unique<Texture2d>(std::move(tex));
    auto* ret=t.get();
    trackTexture(ret,data,TextureKind::Color,pinned);
    texCache[std::move(name)] = std::move(t);
    return ret;
    }
  texCache[std::move(name)] = nullptr;
  return nullptr;
  }

void Resources::indexHdTextures() {
  auto scanDir = [&](const std::filesystem::path& dir, bool overwriteExisting) {
    std::error_code ec;
    if(!std::filesystem::is_directory(dir, ec))
      return;
    size_t count = 0;
    for(auto& e : std::filesystem::directory_iterator(dir, ec)) {
      auto ext = e.path().extension().string();
      for(auto& c : ext)
        c = char(std::toupper(uint8_t(c)));
      if(ext!=".DDS" && ext!=".PNG")
        continue;
      auto key = e.path().stem().string();
      for(auto& c : key)
        c = char(std::toupper(uint8_t(c)));
      // DXT with mipmaps (DDS) over RGBA (PNG): a fraction of the memory
      auto& path = hdTextures[key];
      if(overwriteExisting || path.empty() || ext==".DDS") {
        path = e.path().string();
        ++count;
        }
      }
    if(ec)
      Log::e("textures: unable to read \"",dir.string(),"\"");
    if(count>0)
      Log::i("textures: ",count," of our own from \"",dir.string(),"\"");
    };
  if(const char* dir = std::getenv("JIVAT_TEXTURES"); dir!=nullptr && dir[0]!='\0')
    scanDir(dir, false);
  const auto baseContent = !isStandaloneMode() ? baseContentRoot() : std::filesystem::path();
  std::error_code baseEc;
  const auto baseCanon = baseContent.empty() ? std::filesystem::path()
                                             : std::filesystem::weakly_canonical(baseContent, baseEc);
  const auto baseLex   = baseContent.lexically_normal();
  for(const auto& extra : extraContentDirs()) {
    if(!baseContent.empty()) {
      std::error_code ec;
      const auto canon = std::filesystem::weakly_canonical(extra, ec);
      if((!baseCanon.empty() && !ec && canon == baseCanon) || extra.lexically_normal() == baseLex)
        continue;
      }
    scanDir(extra/"textures", true);
    }
  }

void Resources::indexMaterialMaps() {
  for(const auto& contentRoot : contentDirs()) {
    const auto root = contentRoot / "materials";
    std::ifstream file(root/"materials.json", std::ios::binary);
    if(!file)
      continue;
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    rapidjson::Document table;
    table.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(), text.size());
    if(table.HasParseError() || !table.IsObject()) {
      Log::e("materials: invalid materials.json in \"",root.string(),"\"");
      continue;
      }

  for(auto& entry:table.GetObject()) {
    if(!entry.value.IsObject()) {
      Log::e("materials: invalid entry \"",entry.name.GetString(),"\"");
      continue;
      }
    MaterialMapFiles maps;
    auto pathIn = [&](const rapidjson::Value& object, const char* field, std::string& out,
                      std::string* replacement = nullptr) {
      const auto it = object.FindMember(field);
      if(it==object.MemberEnd())
        return true;
      if(!it->value.IsString())
        return false;
      const std::string name(it->value.GetString(), it->value.GetStringLength());
      const auto relative = std::filesystem::path(name);
      if(name.empty() || name.find('\0')!=std::string::npos || relative.is_absolute() || !FileExt::hasExt(name,"DDS"))
        return false;
      for(const auto& component:relative)
        if(component=="..")
          return false;
      out = (root/relative).lexically_normal().string();
      if(replacement!=nullptr)
        *replacement = (std::filesystem::path("materials")/relative).lexically_normal().generic_string();
      return true;
      };
    auto path = [&](const char* field, std::string& out, std::string* replacement = nullptr) {
      return pathIn(entry.value, field, out, replacement);
      };
    bool valid = path("albedo", maps.albedo, &maps.albedoReplacement) && path("normal", maps.normal) && path("orm", maps.orm);
    if(const auto mode = entry.value.FindMember("antitile"); mode!=entry.value.MemberEnd()) {
      if(!mode->value.IsString()) {
        valid = false;
        } else {
        const std::string_view value(mode->value.GetString(), mode->value.GetStringLength());
        if(value=="offset")
          maps.antitile = Material::Antitile::Offset;
        else if(value=="rotate")
          maps.antitile = Material::Antitile::Rotate;
        else if(value!="off")
          valid = false;
        }
      }
    if(const auto cell = entry.value.FindMember("antitile_cell"); cell!=entry.value.MemberEnd()) {
      if(!cell->value.IsNumber()) {
        valid = false;
        } else {
        const auto value = cell->value.GetDouble();
        if(!std::isfinite(value) || value<=0 || value>std::numeric_limits<float>::max() ||
           float(value)<=0 || !std::isfinite(1.f/float(value)))
          valid = false;
        else
          maps.antitileCell = float(value);
        }
      }
    // Water in a pot clouded with ash and fat: how much of the material's own lit colour covers the clear water.
    if(const auto turbidity = entry.value.FindMember("turbidity"); turbidity!=entry.value.MemberEnd()) {
      if(!turbidity->value.IsNumber() || !std::isfinite(turbidity->value.GetDouble()) ||
         turbidity->value.GetDouble()<0 || turbidity->value.GetDouble()>1)
        valid = false;
      else
        maps.turbidity = float(turbidity->value.GetDouble());
      }
    // A stew: the turbidity is reached over this many cm of liquid (Beer-Lambert), clearer where it is thin.
    if(const auto depth = entry.value.FindMember("turbidity_depth"); depth!=entry.value.MemberEnd()) {
      if(!depth->value.IsNumber() || !std::isfinite(depth->value.GetDouble()) ||
         depth->value.GetDouble()<0 || depth->value.GetDouble()>1e6)
        valid = false;
      else
        maps.turbidityDepth = float(depth->value.GetDouble());
      }
    auto pathInLossless = [&](const rapidjson::Value& object, const char* field, std::string& out) {
      const auto it = object.FindMember(field);
      if(it==object.MemberEnd())
        return true;
      if(!it->value.IsString())
        return false;
      const std::string name(it->value.GetString(), it->value.GetStringLength());
      const auto relative = std::filesystem::path(name);
      if(name.empty() || name.find('\0')!=std::string::npos || relative.is_absolute() ||
         (!FileExt::hasExt(name,"PNG") && !FileExt::hasExt(name,"DDS")))
        return false;
      for(const auto& component:relative)
        if(component=="..")
          return false;
      out = (root/relative).lexically_normal().string();
      return true;
      };
    // Water and waterfall v2 parameters (graphics/watermaterial.h): kind, flowmap, VAT, soft edge, wave scale, absorption.
    if(const auto water = entry.value.FindMember("water"); water!=entry.value.MemberEnd()) {
      if(!WaterMaterial::parse(water->value, maps.water, maps.waterFlow, maps.waterVat,
                               [&](const rapidjson::Value& obj, const char* field, std::string& dst) {
                                 return pathIn(obj, field, dst);
                                 },
                               [&](const rapidjson::Value& obj, const char* field, std::string& dst) {
                                 return pathInLossless(obj, field, dst);
                                 }))
        valid = false;
      }
    // Embers and glowing wood: the material gives off its own albedo colour times this, where the ORM's alpha
    // (DXT5) marks it; it slowly breathes (main.frag, mainGBuffer) and is added by the ambient pass.
    if(const auto emissive = entry.value.FindMember("emissive"); emissive!=entry.value.MemberEnd()) {
      if(!emissive->value.IsNumber() || !std::isfinite(emissive->value.GetDouble()) ||
         emissive->value.GetDouble()<0 || emissive->value.GetDouble()>1)
        valid = false;
      else
        maps.emissive = float(emissive->value.GetDouble());
      }
    // A window lit of an evening (graphics/windowglow.h): the glow above is a candle's behind the texels the ORM's
    // alpha marks, each repeat of the texture a window with its own hours. {} takes the defaults; without
    // `emissive` the record is dropped
    if(const auto window = entry.value.FindMember("window"); window!=entry.value.MemberEnd()) {
      if(!(maps.emissive>0.f) || !WindowGlow::parse(window->value,maps.window))
        valid = false;
      }
    // Hair cards (reports/content/2026-11-npc-hair): strands run along v, the root at v=0; `orm` is the hair map
    // (R shade, G the strand's number, B its depth in the clump), the surface is lit by the hair BRDF.
    if(const auto hair = entry.value.FindMember("hair"); hair!=entry.value.MemberEnd()) {
      if(!hair->value.IsBool())
        valid = false;
      else
        maps.hair = hair->value.GetBool();
      }
    // Strands as ribbons (graphics/mesh/groommesh.cpp): `albedo` is the colour ramp of the hair, looked up by a
    // strand's tint; lit by the hair BRDF as cards are.
    if(const auto strand = entry.value.FindMember("strand"); strand!=entry.value.MemberEnd()) {
      if(!strand->value.IsBool())
        valid = false;
      else
        maps.strand = strand->value.GetBool();
      }
    // An eyeball (reports/content/2026-11-hero-head/eye-shader.md): the wet highlight of the tear film (F0 0.021) by
    // the roughness of `orm`, lit in the shade of the lids the face rig computes per vertex (FaceRig, lid_shade).
    if(const auto eye = entry.value.FindMember("eye"); eye!=entry.value.MemberEnd()) {
      if(!eye->value.IsBool())
        valid = false;
      else
        maps.eye = eye->value.GetBool();
      }
    // Human skin (reports/render-features/2026-12-01-skin-sss/README.md): Separable Screen-Space SSS + skin BRDF.
    if(const auto skin = entry.value.FindMember("skin"); skin!=entry.value.MemberEnd()) {
      if(!skin->value.IsBool())
        valid = false;
      else {
        maps.skin = skin->value.GetBool();
        maps.skinExplicit = true;
        }
      }
    // Height-map Parallax Occlusion Mapping (step D4, reports/render-features/2026-12-01-wet-pom/README.md):
    // `"parallax": 0.03`, `"parallax": true`, or `"parallax": {"scale": 0.03, "source": "alpha"|"ao"}`.
    // Height lives in ORM.a (DXT5, mutually exclusive with emissive) or optionally ORM.r (AO).
    if(const auto parallax = entry.value.FindMember("parallax"); parallax!=entry.value.MemberEnd()) {
      Parallax::Params p;
      bool ok = true;
      if(parallax->value.IsBool()) {
        p.scale = parallax->value.GetBool() ? Parallax::DefaultScale : 0.f;
        } else if(parallax->value.IsNumber()) {
        const double v = parallax->value.GetDouble();
        if(!std::isfinite(v) || v<0.0 || v>double(Parallax::MaxScale))
          ok = false;
        else
          p.scale = float(v);
        } else if(parallax->value.IsObject()) {
        p.scale = Parallax::DefaultScale;
        if(const auto s = parallax->value.FindMember("scale"); s!=parallax->value.MemberEnd()) {
          if(!s->value.IsNumber() || !std::isfinite(s->value.GetDouble()) ||
             s->value.GetDouble()<0.0 || s->value.GetDouble()>double(Parallax::MaxScale))
            ok = false;
          else
            p.scale = float(s->value.GetDouble());
          }
        if(const auto src = parallax->value.FindMember("source"); src!=parallax->value.MemberEnd()) {
          if(!src->value.IsString()) {
            ok = false;
            } else {
            const std::string_view sv(src->value.GetString(), src->value.GetStringLength());
            if(sv=="alpha" || sv=="orm_a")
              p.source = Parallax::Source::Alpha;
            else if(sv=="ao" || sv=="orm_r")
              p.source = Parallax::Source::Ao;
            else
              ok = false;
            }
          }
        } else {
        ok = false;
        }
      if(!ok || (p.scale>0.f && maps.orm.empty()) ||
         (p.scale>0.f && p.source==Parallax::Source::Alpha && maps.emissive>0.f))
        valid = false;
      else
        maps.parallax = p;
      }
    // Both sides of an object's mesh (reports/engine/2026-11-16-modern-trees/two-sided.md): "same" keeps the vertex
    // normal on the side away from the winding, "flip" turns it to the eye; a card is then listed once
    if(const auto sides = entry.value.FindMember("two_sided"); sides!=entry.value.MemberEnd()) {
      if(!sides->value.IsString()) {
        valid = false;
        } else {
        const std::string_view value(sides->value.GetString(), sides->value.GetStringLength());
        if(value=="same")
          maps.twoSided = Material::TwoSided::Same;
        else if(value=="flip")
          maps.twoSided = Material::TwoSided::Flip;
        else if(value!="off")
          valid = false;
        }
      }
    if(const auto scale = entry.value.FindMember("scale"); scale!=entry.value.MemberEnd()) {
      if(!scale->value.IsNumber()) {
        valid = false;
        } else {
        const auto value = scale->value.GetDouble();
        if(!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
          valid = false;
        else
          maps.scale = float(value);
        }
      }
    // World projection uses tile_m metres per repeat. Plain projection uses two planes.
    if(const auto projection = entry.value.FindMember("projection"); projection!=entry.value.MemberEnd()) {
      double tile = 0;
      if(projection->value.IsObject())
        if(const auto it = projection->value.FindMember("tile_m"); it!=projection->value.MemberEnd() && it->value.IsNumber())
          tile = it->value.GetDouble();
      const float units = float(tile*100.0); // the game's centimetres
      if(!std::isfinite(tile) || tile<=0 || tile>1e4 || !(units>0) || !std::isfinite(1.f/units) ||
         maps.antitile!=Material::Antitile::Off)
        valid = false;
      else
        maps.projectionTile = float(tile);
      }
    // Grass along the edges of the strips (b3-rock-material.md, task 2): its own three maps by world position at
    // `tile_m`, where the mesh's v is within `top` of the top edge (v=0) or `bottom` of the foot (v=1) - solid to the
    // first share, tufts to the second (material_projection.glsl). Only with the projection; all three maps
    if(const auto fringe = entry.value.FindMember("fringe"); fringe!=entry.value.MemberEnd()) {
      const auto& value = fringe->value;
      auto band = [&](const char* field, float (&out)[2]) {
        const auto it = value.FindMember(field);
        if(it==value.MemberEnd())
          return true;
        if(!it->value.IsArray() || it->value.Size()!=2 || !it->value[0].IsNumber() || !it->value[1].IsNumber())
          return false;
        const double solid = it->value[0].GetDouble(), end = it->value[1].GetDouble();
        if(!(solid>=0) || !(solid<=end) || !(end<=1))
          return false;
        out[0] = float(solid);
        out[1] = float(end);
        return true;
        };
      double tile = 0;
      if(value.IsObject())
        if(const auto it = value.FindMember("tile_m"); it!=value.MemberEnd() && it->value.IsNumber())
          tile = it->value.GetDouble();
      const bool maps3 = value.IsObject() && value.HasMember("albedo") && value.HasMember("normal") &&
                         value.HasMember("orm");
      if(maps.projectionTile<=0 || !maps3 || !std::isfinite(tile) || tile<=0 || tile>1e4 ||
         !pathIn(value,"albedo",maps.fringeAlbedo) || !pathIn(value,"normal",maps.fringeNormal) ||
         !pathIn(value,"orm",maps.fringeOrm) || !band("top",maps.fringe.top) || !band("bottom",maps.fringe.bottom) ||
         (maps.fringe.top[1]<=0 && maps.fringe.bottom[1]<=0))
        valid = false;
      else
        maps.fringe.tile = float(tile);
      }
    // Living foliage (reports/engine/2026-11-14-living-foliage): the wind moves the mesh's vertices about its X axis,
    // as a tree with "anchor": "tree" (graphics/foliagetree.h), as a bush with "anchor": "bush" (graphics/foliagebush.h),
    // or as a crop field with "anchor": "field", and the low sun shines through (graphics/foliagewind.h).
    // Optional undergrowth performance fields: rt, cast_shadow, shadow_max_dist, cull_px, thin, camera_fade, tint.
    // {} takes the defaults; a wrong value drops the record
    if(const auto foliage = entry.value.FindMember("foliage"); foliage!=entry.value.MemberEnd()) {
      const auto& value = foliage->value;
      FoliageWind::Params p;
      p.on = true;
      auto number = [&](const char* field, float& out, double max) {
        const auto it = value.FindMember(field);
        if(it==value.MemberEnd())
          return true;
        if(!it->value.IsNumber())
          return false;
        const double v = it->value.GetDouble();
        if(!(v>=0) || !(v<=max))
          return false;
        out = float(v);
        return true;
        };
      auto flag = [&](const char* field, bool& out) {
        const auto it = value.FindMember(field);
        if(it==value.MemberEnd())
          return true;
        if(!it->value.IsBool())
          return false;
        out = it->value.GetBool();
        return true;
        };
      bool ok = value.IsObject();
      if(ok)
        if(const auto it = value.FindMember("anchor"); it!=value.MemberEnd()) {
          const std::string_view anchor = it->value.IsString() ? it->value.GetString() : "";
          p.anchor = anchor=="tree" ? FoliageWind::AnchorTree
                   : (anchor=="field" ? FoliageWind::AnchorField
                   : (anchor=="auto" ? FoliageWind::AnchorAuto
                   : (anchor=="bush" ? FoliageWind::AnchorBush : FoliageWind::AnchorLine)));
          ok       = anchor=="tree" || anchor=="line" || anchor=="field" || anchor=="auto" || anchor=="bush";
          }
      if(!ok || !number("wind",p.wind,FoliageWind::MaxScale) || !number("flutter",p.flutter,FoliageWind::MaxScale) ||
         !number("translucency",p.translucency,1.0) || !flag("rt",p.rt) || !flag("cast_shadow",p.castShadow) ||
         !number("shadow_max_dist",p.shadowMaxDist,FoliageBush::MaxShadowDistCm) ||
         !number("cull_px",p.cullPx,FoliageBush::MaxCullPx) ||
         !number("thin",p.thin,FoliageBush::MaxThin) ||
         !number("camera_fade",p.cameraFade,FoliageBush::MaxCameraFadeCm) ||
         !number("tint",p.tint,FoliageBush::MaxTint))
        valid = false;
      else
        maps.foliage = p;
      }
    // Grass (reports/engine/2026-11-14-grass-system): the ground of this texture grows blades round the camera. The
    // field alone leaves the ground's look as it is; with `foliage` or `antitile` the record is dropped
    if(const auto grass = entry.value.FindMember("grass"); grass!=entry.value.MemberEnd()) {
      if(maps.foliage.on || maps.window.on || maps.antitile!=Material::Antitile::Off ||
         !Grass::parse(grass->value,maps.grass))
        valid = false;
      maps.grassOnly = entry.value.MemberCount()==1;
      }
    if(maps.window.on && maps.foliage.on)
      valid = false; // the two share the slot of their numbers (Bucket::foliage)
    // The meadow's own ground (reports/engine/2026-11-14-meadow-ground): two layers by world position under a
    // texture with `grass`, all six maps; `verge` of the ground beside it names that grass. Neither replaces the
    // texture: a record of these fields alone keeps the one the ground has. Not with `projection`: the layers lie
    // by the world's x and z
    if(const auto ground = entry.value.FindMember("ground"); ground!=entry.value.MemberEnd()) {
      const auto& value = ground->value;
      auto layer = [&](const char* name, std::string& albedo, std::string& normal, std::string& orm) {
        const auto it = value.FindMember(name);
        if(it==value.MemberEnd() || !it->value.IsObject())
          return false;
        const auto& l = it->value;
        return l.HasMember("albedo") && l.HasMember("normal") && l.HasMember("orm") &&
               pathIn(l,"albedo",albedo) && pathIn(l,"normal",normal) && pathIn(l,"orm",orm);
        };
      if(!maps.grass.on || maps.projectionTile>0 || !Grass::parse(value,maps.ground) ||
         !layer("sward",maps.swardAlbedo,maps.swardNormal,maps.swardOrm) ||
         !layer("earth",maps.earthAlbedo,maps.earthNormal,maps.earthOrm))
        valid = false;
      // the earth of the notches by a road with `track`: that road's loose layer (graphics/grass/grasstrack.h)
      if(const auto border = value.FindMember("border"); valid && border!=value.MemberEnd()) {
        maps.borderTile = 3.f;
        if(!Grass::parseTile(border->value,maps.borderTile) ||
           !layer("border",maps.border[0],maps.border[1],maps.border[2]))
          valid = false;
        }
      // near volumetric carpet slices (reports/engine/2026-12-07-grass-carpet): array of {albedo, normal}
      if(const auto carpet = value.FindMember("carpet"); valid && carpet!=value.MemberEnd() && maps.ground.carpet.on) {
        const auto& slices = carpet->value["slices"];
        maps.carpetSlices.reserve(slices.Size());
        for(rapidjson::SizeType i=0; i<slices.Size(); ++i) {
          const auto& s = slices[i];
          std::string a, n;
          if(!s.IsObject() || !s.HasMember("albedo") || !s.HasMember("normal") ||
             !pathIn(s,"albedo",a) || !pathIn(s,"normal",n)) {
            valid = false;
            break;
            }
          maps.carpetSlices.push_back({std::move(a),std::move(n)});
          }
        }
      }
    if(const auto verge = entry.value.FindMember("verge"); verge!=entry.value.MemberEnd()) {
      const auto& value = verge->value;
      // not with `window`: the verge keeps its grass's numbers in the slot of the window's (Bucket::foliage)
      bool ok = !maps.grass.on && !maps.foliage.on && !maps.window.on && maps.projectionTile<=0 && Grass::parse(value,maps.verge);
      if(ok) {
        const auto of = value.FindMember("of");
        ok = of!=value.MemberEnd() && of->value.IsString() && of->value.GetStringLength()>0;
        if(ok) {
          maps.vergeOf.assign(of->value.GetString(), of->value.GetStringLength());
          for(auto& c:maps.vergeOf)
            c = char(std::toupper(uint8_t(c)));
          }
        }
      if(!ok)
        valid = false;
      }
    // The cart track's own material (reports/engine/2026-11-15-meadow-road): two layers by world position and the
    // ribbon's three maps in the mesh's uv, all nine; with `verge` or without. Not with what moves the uv or
    // shares the bucket's slots: `projection`, `antitile`, `foliage`, `grass`, `window`
    if(const auto track = entry.value.FindMember("track"); track!=entry.value.MemberEnd()) {
      const auto& value = track->value;
      auto triple = [&](const char* name, const char* a, const char* b, const char* c, std::array<std::string,3>& out) {
        const auto it = value.FindMember(name);
        if(it==value.MemberEnd() || !it->value.IsObject())
          return false;
        const auto& l = it->value;
        return l.HasMember(a) && l.HasMember(b) && l.HasMember(c) &&
               pathIn(l,a,out[0]) && pathIn(l,b,out[1]) && pathIn(l,c,out[2]);
        };
      if(maps.grass.on || maps.foliage.on || maps.window.on || maps.projectionTile>0 ||
         maps.antitile!=Material::Antitile::Off || !Grass::parse(value,maps.track) ||
         !triple("crust","albedo","normal","orm",maps.crust) || !triple("loose","albedo","normal","orm",maps.loose) ||
         !triple("ribbon","tint","normal","mask",maps.ribbon))
        valid = false;
      }
    // Dynamic facial wrinkle maps (reports/render-features/2026-12-01-skin-wrinkles/README.md):
    // shares Bucket::fringeTex, so incompatible with projection/grass/verge/track/antitile and non-skin flags.
    if(const auto wrinkle = entry.value.FindMember("wrinkle"); wrinkle!=entry.value.MemberEnd()) {
      const auto& value = wrinkle->value;
      const bool conflict = maps.hair || maps.strand || maps.eye || (maps.skinExplicit && !maps.skin) ||
                            maps.projectionTile>0 || maps.grass.on || maps.verge.on || maps.track.on ||
                            maps.antitile!=Material::Antitile::Off || maps.parallax.enabled();
      if(conflict || !SkinWrinkle::parseParams(value,maps.wrinkle) ||
         !pathIn(value,"mask",maps.wrinkleMask) || !pathIn(value,"normal",maps.wrinkleNormal) ||
         !pathIn(value,"orm",maps.wrinkleOrm))
        valid = false;
      else
        maps.skin = true;
      }
    // Tiled micro-detail normal map (BK2_DETAIL_NORMAL): shares Bucket::fringeTex, so mutually exclusive with
    // projection/grass/verge/track/antitile/wrinkle and hair/eye/strand.
    if(const auto dn = entry.value.FindMember("detail_normal"); dn!=entry.value.MemberEnd()) {
      const auto& value = dn->value;
      const bool conflict = maps.hair || maps.strand || maps.eye || maps.projectionTile>0 ||
                            maps.grass.on || maps.verge.on || maps.track.on ||
                            maps.antitile!=Material::Antitile::Off || maps.wrinkle.on;
      bool ok = !conflict && value.IsObject() && value.HasMember("texture") &&
                pathIn(value,"texture",maps.detailNormalTex) && !maps.detailNormalTex.empty();
      float scale = 8.f, strength = 0.5f;
      if(ok) {
        if(const auto s = value.FindMember("scale"); s!=value.MemberEnd()) {
          if(!s->value.IsNumber() || !std::isfinite(s->value.GetDouble()) ||
             s->value.GetDouble()<=0.0 || s->value.GetDouble()>256.0)
            ok = false;
          else
            scale = float(s->value.GetDouble());
          }
        if(const auto st = value.FindMember("strength"); st!=value.MemberEnd()) {
          if(!st->value.IsNumber() || !std::isfinite(st->value.GetDouble()) ||
             st->value.GetDouble()<=0.0 || st->value.GetDouble()>2.0)
            ok = false;
          else
            strength = float(st->value.GetDouble());
          }
        }
      if(!ok)
        valid = false;
      else {
        maps.detailNormalScale    = scale;
        maps.detailNormalStrength = strength;
        }
      }
    // Charlie fabric sheen (BK2_SHEEN): grazing wool/linen/velvet sheen [0..1]; encodes in gbufOrm.a with
    // GBufClothBits, so mutually exclusive with hair/strand/eye/skin/foliage/window/emissive/grass/verge/track.
    if(const auto sh = entry.value.FindMember("sheen"); sh!=entry.value.MemberEnd()) {
      const bool conflict = maps.hair || maps.strand || maps.eye || maps.skin || maps.foliage.on ||
                            maps.window.on || maps.emissive>0.f || maps.grass.on || maps.verge.on || maps.track.on;
      if(!sh->value.IsNumber() || !std::isfinite(sh->value.GetDouble()) ||
         sh->value.GetDouble()<0.0 || sh->value.GetDouble()>1.0 ||
         (sh->value.GetDouble()>0.0 && conflict))
        valid = false;
      else
        maps.sheen = float(sh->value.GetDouble());
      }
    // Nanite geometric displacement (docs/nanite-geometry-plan.md Phase 3):
    // `"displacement": {"scale_cm": 4.0, "center": 0.5, "max_subdiv": 8, "fade_start_cm": 800, "fade_end_cm": 1600}`
    // with height in ORM.a (default), ORM.r (`"source": "ao"`), or separate `"height"` map (reuses fringeTex).
    if(const auto disp = entry.value.FindMember("displacement"); disp!=entry.value.MemberEnd()) {
      Displacement::Params dp;
      bool hasHeightPath = false;
      bool ok = Displacement::parseParams(disp->value, dp, hasHeightPath);
      std::string heightPath;
      if(ok && hasHeightPath)
        ok = pathIn(disp->value, "height", heightPath) && !heightPath.empty();
      if(ok && dp.enabled()) {
        const bool baseConflict = maps.hair || maps.strand || maps.eye || maps.skin ||
                                  maps.antitile!=Material::Antitile::Off ||
                                  (maps.projectionTile>0.f && maps.emissive>0.f) ||
                                  maps.foliage.on || maps.grass.on || maps.verge.on || maps.track.on;
        if(baseConflict)
          ok = false;
        if(dp.source==Displacement::Source::HeightMap) {
          if(maps.fringe.tile>0.f || maps.wrinkle.on || maps.detailNormalStrength>0.f)
            ok = false;
          } else {
          if(maps.orm.empty() || (dp.source==Displacement::Source::OrmAlpha && maps.emissive>0.f))
            ok = false;
          }
        }
      if(!ok)
        valid = false;
      else {
        maps.displacement       = dp;
        maps.displacementHeight = std::move(heightPath);
        }
      }
    if(maps.grass.on || maps.verge.on || maps.track.on)
      maps.grassOnly = entry.value.MemberCount()==rapidjson::SizeType(entry.value.HasMember("grass")) +
                       rapidjson::SizeType(entry.value.HasMember("ground")) + rapidjson::SizeType(entry.value.HasMember("verge")) +
                       rapidjson::SizeType(entry.value.HasMember("track"));
    if(!valid) {
      if(entry.value.HasMember("projection") && entry.value.HasMember("displacement"))
        Log::e("materials: invalid projected displacement for ",entry.name.GetString(),
               ". Check height source and tile_m. Use ORM height with fringe. Omit emissive, wrinkle, detail_normal and antitile.");
      else
        Log::e("materials: invalid entry \"",entry.name.GetString(),"\"");
      continue;
      }
    std::string key(entry.name.GetString(), entry.name.GetStringLength());
    for(auto& c:key)
      c = char(std::toupper(uint8_t(c)));
    materialMaps[std::move(key)] = std::move(maps);
    }
    Log::i("materials: ",materialMaps.size()," entries from \"",root.string(),"\"");
    }
  materialMapsPresent = !materialMaps.empty();
  // Immutable after indexing. Landscape workers must not inspect the mutable map table.
  hasProjectedRelief = std::any_of(materialMaps.begin(),materialMaps.end(),[](const auto& entry) {
    return entry.second.projectionTile>0.f && entry.second.displacement.enabled();
    });
  }

const Texture2d* Resources::implLoadMaterialTexture(const std::string& path, TextureKind kind, bool strandRamp) {
  LoadProbe::Requests::add(2,path);
  LoadProbe::Vobs::Scope probe("texture_request");
  if(path.empty())
    return nullptr;
  // HairAsset binds the ramp directly, without a mesh texture-demand owner.
  // Keep it independent of a streamed material that happens to use the same DDS.
  const auto key = (strandRamp ? "strand:" : kind==TextureKind::Normal ? "normal:" :
                    kind==TextureKind::Orm ? "orm:" :
                    kind==TextureKind::WaterVat ? "vat:" : "color:")+path;
  if(auto it = materialTextureCache.find(key); it!=materialTextureCache.end())
    return it->second.get();
  std::unique_ptr<Texture2d> texture;
  LoadProbe::Vobs::Scope loadProbe("texture_load");
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Texture);
  const auto probeT = LoadProbe::now();
  try {
    const bool isVat = (kind==TextureKind::WaterVat);
    const bool pinned = isVat || strandRamp;
    TextureData data=decodeBaseTexture(path,false,textureLoadSkip(pinned));
    const auto fmt = data.pixmap.format();
    const bool okFmt = isVat
        ? (fmt==TextureFormat::RGBA16 || fmt==TextureFormat::RGBA8 || fmt==TextureFormat::DXT5)
        : (fmt==TextureFormat::DXT5 || (kind!=TextureKind::Normal && fmt==TextureFormat::DXT1));
    if(!okFmt) {
      Log::e("materials: unsupported format in \"",path,"\"");
      } else {
      data.useMipmap = isVat ? false : (data.pixmap.mipCount()>1);
      data.source=path;
      texture=std::make_unique<Texture2d>(device().texture(data.pixmap,data.useMipmap));
      trackTexture(texture.get(),data,kind,pinned);
      textureRecords.at(texture.get()).sourceKind=TextureSource::Material;
      }
    }
  catch(...) {
    Log::e("materials: unable to load \"",path,"\"");
    }
  const auto ret = texture.get();
  if(ret!=nullptr)
    LoadProbe::countTexture(*ret,probeT);
  materialTextureCache.emplace(key,std::move(texture));
  return ret;
  }

Texture2d Resources::implLoadTextureUncached(std::string_view name, bool forceMips) {
  LoadProbe::Vobs::Scope probe("texture_load");
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Texture);
  auto decoded=implDecodeTexture(name,forceMips);
  try {
    return decoded.pixmap.isEmpty() ? Texture2d() : device().texture(decoded.pixmap,decoded.useMipmap);
    }
  catch(const std::exception& error) {
    Log::e("textures: unable to upload \"",name,"\": ",error.what());
    return {};
    }
  }

static PackedMesh::TextureTail archivedTail(PackedMeshCache& cache,std::string_view digest,
                                            uint32_t skip,const std::string& file) {
  using Profile=LoadProbe::Publication;
  auto* probe=Profile::current;
  const auto start=probe ? Profile::Clock::now() : Profile::Clock::time_point{};
  try {
    auto tail=PackedMesh::readTextureTail(cache,digest,skip);
    if(probe && !tail.pixels.isEmpty()) {
      ++probe->ddsArchive.count;
      probe->ddsArchive.elapsed+=Profile::Clock::now()-start;
      }
    return tail;
    }
  catch(const std::exception& e) {
    Log::e("PackedMesh DDS: ",file,": ",e.what(),", using source");
    return {};
    }
  }

Resources::TextureData Resources::implDecodeTexture(std::string_view name, bool forceMips, uint32_t skipMips) {
  if(isHeadless() || name.empty())
    return {};

  if(!hdTextures.empty() && FileExt::hasExt(name,"TGA")) {
    std::string key(name.substr(0,name.size()-4));
    for(auto& c:key)
      c = char(std::toupper(uint8_t(c)));
    if(auto it = hdTextures.find(key); it!=hdTextures.end()) {
      try {
        TextureData decoded=decodeBaseTexture(it->second,true,skipMips);
        if(census)
          census->replaced(name,it->second);
        return decoded;
        }
      catch(...) {
        Log::e("textures: unable to load \"",it->second,"\"");
        }
      }
    }

  if(baseTextures.enabled && FileExt::hasExt(name,"TGA")) {
    std::string key(name.substr(0,name.size()-4));
    for(auto& c:key)
      c = char(std::toupper(static_cast<unsigned char>(c)));
    if(const auto it = baseTextures.files.find(key); it!=baseTextures.files.end()) {
      try {
        const auto path=baseTextures.dir/it->second;
        TextureData decoded;
        // Only the immutable base can use offline mips. Promotions need the
        // original dimensions and DDS path, even when the first load is a tail.
        if(loadingTextureTail && skipMips && packedMeshCache) {
          const auto hash=packedAssetDigests.find(it->second);
          if(hash!=packedAssetDigests.end()) {
            auto tail=archivedTail(*packedMeshCache,hash->second,skipMips,it->second);
            if(!tail.pixels.isEmpty()) {
              decoded.source=path;
              decoded.width=tail.width;
              decoded.height=tail.height;
              decoded.mipCount=tail.levels;
              decoded.firstMip=uint8_t(tail.levels-tail.pixels.mipCount());
              decoded.useMipmap=forceMips || tail.pixels.mipCount()>1;
              decoded.pixmap=std::move(tail.pixels);
              }
            }
          }
        if(decoded.pixmap.isEmpty())
          decoded=decodeBaseTexture(path,forceMips,skipMips);
        if(!decoded.pixmap.isEmpty()) {
          if(census)
            census->replaced(name,"base/textures/"+it->second);
          return decoded;
          }
        Log::e("base: unable to load texture \"",it->second,"\"");
        }
      catch(const std::exception& error) {
        Log::e("base: unable to load texture \"",it->second,"\": ",error.what());
        }
      }
    }

  Log::e("base: unable to load texture \"",name,"\"");
  if(census) census->missing(name,"texture unavailable");
  return {};
  }

Resources::TextureData Resources::decodeBaseTexture(const std::filesystem::path& path, bool forceMips, uint32_t skipMips) {
  if(skipMips!=0 && FileExt::hasExt(path.string(),"DDS")) {
    auto input=[&] {
      LoadProbe::Publication::Scope open(&LoadProbe::Publication::ddsOpen);
      return Tempest::RFile(path.string());
      }();
    LoadProbe::Publication::Scope read(&LoadProbe::Publication::ddsRead);
    // The whole chain's size from the header, then the tail reader starts again at the header.
    std::array<uint8_t,128> header{};
    const auto got=input.read(header.data(),header.size());
    if(input.unget(got)!=got)
      throw std::runtime_error("unable to rewind \""+path.string()+"\"");
    auto tail=Pixmap::loadDdsMipTail(input,skipMips);
    // A small DDS cannot skip a level. Reuse its open handle for the full chain.
    if(tail.isEmpty()) {
      if(input.unget(got)!=got)
        throw std::runtime_error("unable to rewind DDS "+path.string());
      tail=Pixmap::loadDdsMipTail(input,0);
      }
    if(!tail.isEmpty()) {
      const auto word=[&](size_t at) {
        return uint32_t(header[at])|uint32_t(header[at+1])<<8|uint32_t(header[at+2])<<16|uint32_t(header[at+3])<<24;
        };
      TextureData ret;
      ret.useMipmap=forceMips || tail.mipCount()>1;
      ret.source=path;
      ret.height=got==header.size() ? word(12) : tail.h();
      ret.width=got==header.size() ? word(16) : tail.w();
      ret.mipCount=std::max(tail.mipCount(),got==header.size() ? std::max(1u,word(28)) : tail.mipCount());
      ret.firstMip=uint8_t(std::min<uint32_t>(ret.mipCount-tail.mipCount(),255));
      ret.pixmap=std::move(tail);
      return ret;
      }
    }
  TextureData decoded;
  decoded.source=path;
  if(FileExt::hasExt(path.string(),"PNG")) {
    decoded.pixmap=Tempest::Pixmap(path.string());
    decoded.useMipmap=true; // device.texture(pm) generates mips for non-DXT originals.
    } else {
    decoded.pixmap=Tempest::Pixmap(path.string());
    decoded.useMipmap=forceMips || decoded.pixmap.mipCount()>1;
    }
  decoded.width=decoded.pixmap.w();
  decoded.height=decoded.pixmap.h();
  decoded.mipCount=std::max(1u,decoded.pixmap.mipCount());
  return decoded;
  }

bool Resources::TextureRecord::wanted() const {
  return pinned || std::any_of(demand.begin(),demand.end(),[](uint32_t count) { return count!=0; });
  }

void Resources::trackTexture(Texture2d* texture, const TextureData& data, TextureKind kind, bool pinned) {
  TextureRecord record;
  record.texture=texture;
  record.source=data.source;
  if(data.source.parent_path()==baseTextures.dir)
    record.sourceKind=TextureSource::Base;
  else if(kind!=TextureKind::Color || data.source.parent_path().filename()=="materials")
    record.sourceKind=TextureSource::Material;
  else if(std::any_of(hdTextures.begin(),hdTextures.end(),[&](const auto& entry) { return entry.second==data.source.string(); }))
    record.sourceKind=TextureSource::Hd;

  record.format=texture->format();
  record.kind=kind;
  record.mipmaps=data.useMipmap;
  record.pinned=pinned;
  record.firstMip=data.firstMip;
  record.width=data.width;
  record.height=data.height;
  record.mipCount=data.mipCount;
  // A readable tail: a DDS with more than one level and both sides at least 128.
  if(FileExt::hasExt(data.source.string(),"DDS"))
    record.lowest=std::max(data.firstMip,TextureLevels::lowest(data.width,data.height,data.mipCount));
  record.bytes=LoadProbe::textureBytes(*texture);
  auto entry=textureRecords.emplace(texture,std::move(record)).first;
  updateNearTailTime();
  queueTexture(entry->second);
  }

uint32_t Resources::textureLoadSkip(bool pinned) const {
  if(pinned || !textureStreaming || textureSkipMips==0)
    return 0;
  // World load with levels: the coarsest allowed level (the DDS reader stops there), whatever the scope.
  if(textureScreen && textureStartup.load()!=0)
    return TextureLevels::CoarsestRead;
  return loadingTextureTail ? textureSkipMips : 0;
  }

Resources::TextureLoadScope::TextureLoadScope(bool tail):previous(loadingTextureTail) {
  loadingTextureTail=tail;
  }

Resources::TextureLoadScope::~TextureLoadScope() {
  loadingTextureTail=previous;
  }

void Resources::updateNearTailTime() {
  const auto now=std::chrono::steady_clock::now();
  const auto elapsed=std::chrono::duration<double>(now-nearTailUpdated).count();
  nearTailSeconds+=elapsed*double(nearTailTextures.size());
  // Missing and promotion queues hold exactly the wanted textures resident coarser than wanted.
  // the shortfall: wanted textures short of the level of their present demand (textureflow.h)
  shortfallSeconds+=elapsed*double(textureFlow.shortfall());
  textureFlow.integrate(elapsed);
  textureFlow.bursts.tick(now);
  nearTailUpdated=now;
  }

uint8_t Resources::tailLevel(const TextureRecord& record) const {
  return uint8_t(std::min<uint32_t>(textureSkipMips,record.lowest));
  }

uint8_t Resources::wantedLevel(const TextureRecord& record, uint32_t stage, bool present) const {
  if(!textureStreaming || textureSkipMips==0 || record.lowest==0 || record.pinned ||
     record.distances.count(TextureAlwaysFull)!=0)
    return 0;
  const auto tail=tailLevel(record);
  // The ring rule: the whole chain within ring 2, the tail further away.
  if(!textureScreen || (record.ringNeeds.empty() && record.resolutions.empty()))
    return !record.distances.empty() && record.distances.begin()->first<=2 ? 0 : tail;
  uint8_t level=record.lowest;
  if(!record.ringNeeds.empty())
    level=std::min<uint8_t>(level,record.ringNeeds.begin()->first<=2 ? 0 : tail);
  if(!record.resolutions.empty())
    level=std::min(level,resolutionLevel(record,stage,present));
  return level;
  }

std::tuple<uint64_t,uint64_t,uintptr_t> Resources::textureDemotionKey(const TextureRecord& record) const {
  const auto identity=reinterpret_cast<uintptr_t>(record.texture);
  if(!textureScreen) {
    const auto distance=record.distances.empty() ? UINT32_MAX : record.distances.begin()->first;
    return {uint64_t(UINT32_MAX-distance),record.lastNeededFull,identity};
    }
  const auto keep=TextureLevels::chainBytes(record.format,record.width,record.height,record.mipCount,wantedLevel(record));
  const auto gain=record.bytes>keep ? record.bytes-keep : 0;
  return {UINT64_MAX-gain,record.lastNeededFull,identity};
  }

void Resources::unqueueTexture(TextureRecord& record) {
  updateNearTailTime();
  flowLeave(record);
  nearTailTextures.erase(&record);
  textureIdle.erase({record.lastDemand,reinterpret_cast<uintptr_t>(record.texture)});
  textureMissing.erase(&record);
  texturePromotions.erase(&record);
  textureDemotions.erase({record.demoteAt,reinterpret_cast<uintptr_t>(record.texture)});
  if(auto found=textureDemotionLru.find(record.demotionKey); found!=textureDemotionLru.end() && found->second==&record)
    textureDemotionLru.erase(found);
  }

void Resources::queueTexture(TextureRecord& record) {
  if(record.resident && record.tail() && !record.distances.empty() && record.distances.begin()->first<=1)
    nearTailTextures.insert(&record);
  if(record.wanted()) {
    const auto wanted=wantedLevel(record);
    if(!record.failed) {
      if(!record.resident)
        textureMissing.insert(&record);
      else if(record.firstMip>wanted)
        texturePromotions.insert(&record);
      if(!record.resident || record.firstMip>wanted)
        flowEnter(record,wanted);
      }
    // Lowering waits five seconds of eligibility. An owner judged by the ring rule keeps it within ring 3.
    const auto& rings=textureScreen ? record.ringNeeds : record.distances;
    const bool hold=!rings.empty() && rings.begin()->first<=3;
    const bool eligible=textureScreen ? wanted>record.firstMip && !hold : wanted!=0 && !hold;
    if(eligible) {
      if(record.demoteAt==std::chrono::steady_clock::time_point{})
        record.demoteAt=std::chrono::steady_clock::now()+std::chrono::seconds(5);
      if(record.resident && record.firstMip<wanted && !record.failed) {
        if(record.demoteAt<=std::chrono::steady_clock::now()) {
          record.demotionKey=textureDemotionKey(record);
          textureDemotionLru.emplace(record.demotionKey,&record);
          } else {
          textureDemotions.emplace(std::make_pair(record.demoteAt,reinterpret_cast<uintptr_t>(record.texture)),&record);
          }
        }
      } else {
      record.demoteAt={};
      }
    } else if(record.resident) {
    record.demoteAt={};
    textureIdle.emplace(std::make_pair(record.lastDemand,reinterpret_cast<uintptr_t>(record.texture)),&record);
    }
  flowSettle(record);
  }

void Resources::requeueTextures(const std::function<void()>& change) {
  ++textureRequeues;
  for(auto& entry:textureRecords)
    unqueueTexture(entry.second);
  change();
  for(auto& entry:textureRecords)
    queueTexture(entry.second);
  }

void Resources::configureTextures(std::string_view budget, std::string_view skipMips, std::string_view target,
                                  std::string_view screenMips, std::string_view lookAhead) {
  if(inst==nullptr)
    return;
  const auto* enabled=std::getenv("JIVAT_TEXTURE_STREAMING");
  const auto* budgetEnv=std::getenv("JIVAT_TEXTURE_BUDGET_MB");
  const auto* targetEnv=std::getenv("JIVAT_TEXTURE_TARGET_MB");
  const auto* mipsEnv=std::getenv("JIVAT_TEXTURE_MIPS");
  const auto* skipEnv=std::getenv("JIVAT_TEXTURE_FAR_SKIP_MIPS");
  const auto* screenEnv=std::getenv("JIVAT_TEXTURE_SCREEN_MIPS");
  const auto* reserveEnv=std::getenv("JIVAT_TEXTURE_MIP_RESERVE");
  const auto* jumpEnv=std::getenv("JIVAT_TEXTURE_JUMP_MS");
  const auto integer=[](std::string_view value, int64_t fallback, const char* field, int64_t maximum) -> int64_t {
    if(value.empty())
      return fallback;
    std::string text(value);
    char* end=nullptr;
    const auto result=std::strtoll(text.c_str(),&end,10);
    if(end==text.c_str() || *end!='\0' || result<0 || result>maximum)
      throw std::runtime_error(std::string(field)+" must be a nonnegative integer");
    return result;
    };
  // absent, empty or auto: the budget follows the target, the target follows the device (texturebudget.h)
  const auto budgetChoice=TextureBudget::choose(budgetEnv,budget,"texture_budget_mb");
  const auto skip=integer(skipEnv!=nullptr ? std::string_view(skipEnv) : skipMips,2,"texture_far_skip_mips",UINT32_MAX);
  const auto targetChoice=TextureBudget::choose(targetEnv,target,"texture_target_mb");
  const auto vram=TextureBudget::choose(std::getenv("JIVAT_TEXTURE_VRAM_MB"),{},"JIVAT_TEXTURE_VRAM_MB");
  const auto screen=integer(screenEnv!=nullptr ? std::string_view(screenEnv) : screenMips,1,"texture_screen_mips",1);
  const auto reserve=integer(reserveEnv!=nullptr ? std::string_view(reserveEnv) : std::string_view(),1,
                             "JIVAT_TEXTURE_MIP_RESERVE",16);
  const auto jumpMs=integer(jumpEnv!=nullptr ? std::string_view(jumpEnv) : std::string_view(),300,"JIVAT_TEXTURE_JUMP_MS",60000);
  const auto flow=inst->configureTextureFlow(lookAhead);
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  inst->requeueTextures([&] {
    inst->textureStreaming=enabled==nullptr || std::strcmp(enabled,"0")!=0;
    inst->textureSkipMips=inst->textureStreaming && (mipsEnv==nullptr || std::strcmp(mipsEnv,"0")!=0) ? uint32_t(skip) : 0;
    inst->textureScreen=screen!=0;
    inst->textureReserve=uint32_t(reserve);
    inst->textureJumpMs=uint32_t(jumpMs);
    flow();
    inst->textureOverBudget=false;
    inst->setTextureBudget(budgetChoice,targetChoice,vram);
    });
  }

bool Resources::textureScreenMips() {
  return inst!=nullptr && inst->textureScreen;
  }

uint32_t Resources::textureMipReserve() {
  return inst!=nullptr ? inst->textureReserve.load() : 1;
  }

float Resources::textureViewScaleLog2() {
  return inst!=nullptr ? inst->textureViewScale.load() : 11.f;
  }

void Resources::setTextureView(float height, float fovYDegrees) {
  if(inst==nullptr || inst->dev==nullptr)
    return;
  const auto scale=TextureLevels::viewScale(height,fovYDegrees);
  if(!(scale>0))
    return;
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  // A larger scale needs sharper levels at once; a smaller one waits for three eighths of a level, so an aim that
  // narrows the view over several frames requeues the textures a few times, not every frame.
  constexpr float Slack=0.125f;
  const float current=inst->textureViewScale.load();
  if(scale<=current && scale>=current-3*Slack)
    return;
  inst->requeueTextures([&] { inst->textureViewScale=scale+Slack; });
  }

Resources::TextureStats Resources::textureStats() {
  if(inst==nullptr)
    return {};
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  inst->updateNearTailTime();
  TextureStats stats;
  stats.promoted=inst->texturesPromoted;
  stats.demoted=inst->texturesDemoted;
  stats.promotionQueue=inst->texturePromotions.size();
  stats.nearTailCount=inst->nearTailTextures.size();
  stats.nearTailSeconds=inst->nearTailSeconds;
  stats.shortfallCount=inst->textureFlow.shortfall();
  stats.shortfallSeconds=inst->shortfallSeconds;
  stats.loadsInFlight=inst->textureReloads.size();
  stats.demandCalls=inst->textureDemandCalls;
  stats.requeues=inst->textureRequeues;
  stats.loadsStarted=inst->textureLoadsStarted;
  stats.jumps=inst->textureJumps;
  stats.jumpsOpen=inst->textureJumpsUnresolved+(inst->textureJump.open ? 1 : 0);
  stats.jumpSyncMsMax=inst->textureJumpSyncMsMax;
  stats.jumpZeroMsMax=inst->textureJumpZeroMsMax;
  inst->textureFlowStats(stats);
  for(const auto& queue:inst->recycled)
    stats.retiredBytes+=queue.textureBytes;
  stats.liveBytes=Texture2d::liveBytes();
  stats.count=Texture2d::liveCount();
  stats.peakBytes=Texture2d::peakBytes();
  stats.evicted=inst->texturesEvicted;
  stats.reloaded=inst->texturesReloaded;
  stats.categoryBytes[size_t(TextureCategory::Other)]=stats.liveBytes;
  stats.categoryCount[size_t(TextureCategory::Other)]=stats.count;
  uint64_t coarser=0;
  for(const auto& entry:inst->textureRecords) {
    const auto& record=entry.second;
    if(!record.resident)
      continue;
    const auto bytes=record.bytes;
    (record.tail() ? stats.tailBytes : stats.fullBytes)+=bytes;
    if(record.firstMip!=0) {
      stats.levelBytes[std::min<size_t>(record.firstMip,stats.levelBytes.size()-1)]+=bytes;
      coarser+=bytes;
      }
    stats.sourceBytes[size_t(record.sourceKind)]+=bytes;
    if(!record.tail()) {
      stats.sourceFullBytes[size_t(record.sourceKind)]+=bytes;
      if(record.hasTail() && inst->textureStreaming && inst->textureSkipMips!=0 &&
         !record.pinned && record.distances.count(TextureAlwaysFull)==0 && // ring-rule owners: measured ones key by class
         !(inst->textureScreen ? record.ringNeeds : record.distances).empty() &&
         (inst->textureScreen ? record.ringNeeds : record.distances).begin()->first<=2)
        stats.fullRing2Bytes+=bytes;
      }
    if(record.category==TextureCategory::Other)
      continue;
    stats.categoryBytes[size_t(record.category)]+=bytes;
    stats.categoryCount[size_t(record.category)]+=1;
    stats.categoryBytes[size_t(TextureCategory::Other)]-=bytes;
    stats.categoryCount[size_t(TextureCategory::Other)]-=1;
    }
  uint64_t tracked=0, trackedFull=0;
  for(const auto bytes:stats.sourceBytes)
    tracked+=bytes;
  for(const auto bytes:stats.sourceFullBytes)
    trackedFull+=bytes;
  stats.fullBytes=stats.liveBytes-stats.tailBytes;
  // Untracked payloads (UI, colours, a replacement not yet published) count as whole chains.
  stats.levelBytes[0]=stats.liveBytes>coarser ? stats.liveBytes-coarser : 0;
  stats.sourceBytes[size_t(TextureSource::Other)]+=stats.liveBytes-tracked;
  stats.sourceFullBytes[size_t(TextureSource::Other)]+=stats.fullBytes-trackedFull;
  inst->textureBudgetStats(stats);
  return stats;
  }

uint64_t Resources::textureGeneration() {
  if(inst==nullptr)
    return 0;
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  return inst->textureEpoch;
  }

std::vector<const Texture2d*> Resources::textureChanges(uint64_t since) {
  if(inst==nullptr)
    return {};
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  std::vector<const Texture2d*> changed;
  const auto first=inst->changedTextures.upper_bound({since,std::numeric_limits<uintptr_t>::max()});
  for(auto it=first;it!=inst->changedTextures.end();++it)
    changed.push_back(it->second);
  return changed;
  }

// Bench `deterministic on` (common/testbench.cpp, reports/engine/2026-11-03-streaming-optimisation/deterministic-shots.md).
// The level lowering runs on a wall-clock delay and on memory pressure: with `benchTexturesSettle` texturesReady()
// also waits for the timed demotions, loads in flight and, above the texture target, the demotion queue (below it
// the queue never moves); while `benchTexturesFrozen` updateTextures() changes nothing, so levels depend on the view.
bool benchTexturesSettle = false;
bool benchTexturesFrozen = false;

bool Resources::texturesReady() {
  if(inst==nullptr || inst->dev==nullptr)
    return true;
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  if(benchTexturesSettle && (!inst->textureDemotions.empty() || !inst->textureReloads.empty() ||
                             (!inst->textureDemotionLru.empty() && Texture2d::liveBytes()>inst->textureTarget)))
    return false;
  return inst->textureMissing.empty() && inst->texturePromotions.empty();
  }

std::string Resources::texturesWaitState() {
  if(inst==nullptr || inst->dev==nullptr)
    return "none";
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  return "missing="+std::to_string(inst->textureMissing.size())+" promotions="+std::to_string(inst->texturePromotions.size())+
         " demotions="+std::to_string(inst->textureDemotions.size())+" demotion_lru="+std::to_string(inst->textureDemotionLru.size())+
         " reload="+std::to_string(inst->textureReloads.size())+" settle="+std::to_string(int(benchTexturesSettle));
  }

TextureFormat Resources::textureFormat(const Texture2d* texture) {
  if(texture==nullptr)
    return TextureFormat::Undefined;
  if(inst==nullptr)
    return texture->format();
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  if(auto record=inst->textureRecords.find(texture); record!=inst->textureRecords.end())
    return record->second.format;
  return texture->format();
  }

void Resources::textureDemand(const Material& material, TextureCategory category, bool add, uint32_t distance) {
  textureDemand(material,category,add,TextureNeed{distance,TextureLevels::NoExponent});
  }

void Resources::textureDemand(const Material& material, TextureCategory category, bool add, const TextureNeed& need) {
  LoadProbe::Vobs::Scope probe("texture_demand");
  if(inst==nullptr || inst->dev==nullptr)
    return;
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  inst->implTextureDemand(material,category,add ? nullptr : &need,add ? &need : nullptr);
  }

void Resources::textureDemand(const Material& material, TextureCategory category, const TextureNeed& from, const TextureNeed& to) {
  LoadProbe::Vobs::Scope probe("texture_demand");
  if(inst==nullptr || inst->dev==nullptr)
    return;
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  inst->implTextureDemand(material,category,&from,&to);
  }

void Resources::textureDemand(std::span<const TextureChange> changes) {
  LoadProbe::Vobs::Scope probe("texture_demand");
  if(inst==nullptr || inst->dev==nullptr || changes.empty())
    return;
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  for(auto& change:changes)
    if(change.owners)
      inst->implTextureDemand(*change.material,change.category,change.from ? &*change.from : nullptr,
                              change.to ? &*change.to : nullptr,change.owners);
  }

void Resources::implTextureDemand(const Material& material, TextureCategory category, const TextureNeed* release,
                                  const TextureNeed* add, uint32_t owners) {
  ++textureDemandCalls;
  // the fringe's maps are asked at the density of its material: finer than the layer's own tile needs, never coarser.
  // The maps of the ground's two layers (Material::layers) as well: of the meadow and of the road with its verge
  const auto& ground=material.layers;
  std::array<const Texture2d*,30+2*Grass::MaxCarpetSlices> maps={
                                        material.tex,material.normal,material.orm,material.waterVat,
                                        material.fringe.albedo,material.fringe.normal,material.fringe.orm,
                                        material.wrinkle.mask,material.wrinkle.normal,material.wrinkle.orm,
                                        material.detailNormal.normal,material.displacement.height,
                                        ground.sward[0],ground.sward[1],ground.sward[2],
                                        ground.earth[0],ground.earth[1],ground.earth[2],
                                        ground.border[0],ground.border[1],ground.border[2],
                                        ground.crust[0],ground.crust[1],ground.crust[2],
                                        ground.loose[0],ground.loose[1],ground.loose[2],
                                        ground.ribbon[0],ground.ribbon[1],ground.ribbon[2]};
  for(size_t i=0; i<Grass::MaxCarpetSlices; ++i) {
    maps[30+2*i]   = ground.carpetAlbedo[i];
    maps[30+2*i+1] = ground.carpetNormal[i];
    }
  const auto unique=[&](const Texture2d* texture, size_t index) {
    for(size_t i=0;i<index && i<maps.size();++i)
      if(maps[i]==texture)
        return false;
    return texture!=nullptr;
    };
  const auto take=[owners](auto& histogram, auto key) {
    const auto found=histogram.find(key);
    assert(found!=histogram.end() && found->second>=owners);
    if(found!=histogram.end() && found->second>=owners && (found->second-=owners)==0)
      histogram.erase(found);
    };
  bool unmatched=false;
  const auto visit=[&](const Texture2d* texture) {
    auto entry=textureRecords.find(texture);
    if(entry==textureRecords.end())
      return;
    auto& record=entry->second;
    auto& count=record.demand[size_t(category)];
    if(release!=nullptr && count<owners) {
      if(!unmatched) {
        Log::e("textures: demand released without an owner");
        unmatched=true;
        }
      assert(count>=owners && "texture demand released without an owner");
      return;
      }
    const bool neededFull=record.wanted() && wantsFull(record);
    if(release!=nullptr) {
      count-=owners;
      take(record.distances,release->ring);
      if(release->resolution==TextureLevels::NoExponent)
        take(record.ringNeeds,release->ring);
      else {
        take(record.resolutions,release->resolution);
        take(record.presents,presentOf(*release));
        }
      }
    if(add!=nullptr) {
      count+=owners;
      record.distances[add->ring]+=owners;
      if(add->resolution==TextureLevels::NoExponent)
        record.ringNeeds[add->ring]+=owners;
      else {
        record.resolutions[add->resolution]+=owners;
        record.presents[presentOf(*add)]+=owners;
        }
      }
    const bool needsFull=record.wanted() && wantsFull(record);
    // A fully resident chain still wanted in full has no queue entry. This
    // also holds when one of several owners moves or leaves. Keep the old
    // timestamps until any existing queue keys have been removed.
    const bool unchanged=record.resident && !record.tail() && neededFull && needsFull;
    if(!unchanged) unqueueTexture(record);
    record.lastDemand=++textureClock;
    if(neededFull || needsFull)
      record.lastNeededFull=record.lastDemand;
    for(size_t i=0;i<record.demand.size();++i)
      if(record.demand[i]!=0) {
        record.category=TextureCategory(i);
        break;
        }
    if(!unchanged) queueTexture(record);
    };
  // Each identity once: animation frames, then the maps not among them.
  for(size_t i=0;i<material.frames.size();++i)
    if(std::find(material.frames.begin(),material.frames.begin()+ptrdiff_t(i),material.frames[i])==material.frames.begin()+ptrdiff_t(i) &&
       material.frames[i]!=nullptr)
      visit(material.frames[i]);
  for(size_t i=0;i<maps.size();++i)
    if(maps[i]!=nullptr && unique(maps[i],i) && std::find(material.frames.begin(),material.frames.end(),maps[i])==material.frames.end())
      visit(maps[i]);
  }

void Resources::retireTexture(Texture2d&& texture) {
  if(texture.isEmpty())
    return;
  auto& queue=recycled[recycleBin()];
  queue.textureBytes+=LoadProbe::textureBytes(texture);
  texture.markRetired();
  queue.textures.emplace_back(std::move(texture));
  }

void Resources::notifyTextureChanged(TextureRecord& record) {
  const auto identity=reinterpret_cast<uintptr_t>(record.texture);
  changedTextures.erase({record.changedGeneration,identity});
  record.changedGeneration=textureEpoch+1;
  changedTextures.emplace(std::make_pair(record.changedGeneration,identity),record.texture);
  texturePayloadChanged=true;
  }

void Resources::publishTexture(const std::shared_ptr<TextureReload>& reload) {
  if(!reload || reload->ready.isEmpty())
    return;
  auto& record=textureRecords.at(reload->identity);
  unqueueTexture(record);
  record.loading=false;
  const auto wanted=wantedLevel(record);
  const auto level=reload->level;
  const auto& rings=textureScreen ? record.ringNeeds : record.distances;
  const bool hold=!rings.empty() && rings.begin()->first<=3;
  const bool delayElapsed=record.demoteAt!=std::chrono::steady_clock::time_point{} &&
                          record.demoteAt<=std::chrono::steady_clock::now();
  // The unpublished replacement is already included in the live counter.
  const auto liveWithoutReplacement=Texture2d::liveBytes()-LoadProbe::textureBytes(reload->ready);
  const bool pressure=liveWithoutReplacement>textureTarget;
  bool publish=false;
  if(record.wanted()) {
    if(!record.resident)
      publish=textureScreen || level<=wanted; // the ring rule fills a placeholder with a tail only where it is wanted
    else if(level<record.firstMip)
      publish=true;
    else if(level>record.firstMip)
      publish=level<=wanted && !hold && delayElapsed && pressure;
    }
  if(publish) {
    const bool wasResident=record.resident;
    const auto previous=record.firstMip;
    if(wasResident)
      retireTexture(std::move(*record.texture));
    *record.texture=std::move(reload->ready);
    record.bytes=LoadProbe::textureBytes(*record.texture);
    record.resident=true;
    record.firstMip=level;
    notifyTextureChanged(record);
    FrameProfile::textureEvent(FrameProfile::TextureActivity::Publish);
    record.flowPublished=true;
    if(!wasResident) {
      ++texturesReloaded;
      ++record.reloads;
      }
    else if(level<previous)
      ++texturesPromoted;
    else if(level>previous)
      ++texturesDemoted;
    }
  queueTexture(record);
  textureReloads.erase(std::remove(textureReloads.begin(),textureReloads.end(),reload),textureReloads.end());
  }

void Resources::startTextureLoad(TextureRecord& record, uint8_t level, bool lowering) {
  auto reload=std::make_shared<TextureReload>();
  reload->identity=record.texture;
  reload->level=level;
  reload->lowering=lowering;
  ++textureLoadsStarted;
  record.loading=true;
  flowStarted(record,*reload,level);
  reload->pending=std::async(std::launch::async,[path=record.source,mipmaps=record.mipmaps,level,device=dev,
                                                 progress=reload->progress] {
    const auto started=LoadProbe::now();
    progress->reach(TextureFlow::Phase::Reading);
    FrameProfile::TextureWork reading(FrameProfile::TextureActivity::Read);
    auto data=Resources::decodeBaseTexture(path,mipmaps,level);
    reading.finish();
    progress->reach(TextureFlow::Phase::Uploading);
    FrameProfile::TextureWork uploading(FrameProfile::TextureActivity::Upload);
    auto texture=device->textureAsync(data.pixmap,data.useMipmap);
    uploading.finish();
    if(texture.isEmpty())
      throw std::runtime_error("texture reload returned an empty image");
    LoadProbe::countTexture(texture,started);
    FrameProfile::textureEvent(FrameProfile::TextureActivity::Complete);
    progress->reach(texture.uploadReady() ? TextureFlow::Phase::Ready : TextureFlow::Phase::Done);
    return TextureReload::Payload{std::move(texture),data.firstMip};
    });
  textureReloads.push_back(std::move(reload));
  }

void Resources::updateTextures(ChunkResidency* residency) {
  FrameProfile::Scope timing(FrameProfile::Zone::TextureUpdate);
  if(inst==nullptr || inst->dev==nullptr || benchTexturesFrozen)
    return;
  std::lock_guard<std::recursive_mutex> guard(inst->sync);
  auto& resources=*inst;
  resources.updateTextureBudget(false);
  resources.updateNearTailTime();
  auto liveBytes=Texture2d::liveBytes();
  const auto finish=[&] {
    if(resources.texturePayloadChanged) {
      ++resources.textureEpoch;
      resources.texturePayloadChanged=false;
      }
    if(liveBytes<=resources.textureBudget) {
      resources.textureOverBudget=false;
      } else if(resources.textureStreaming && resources.textureIdle.empty() && !resources.textureOverBudget &&
              !resources.textureBudgetFollows) {
      Log::i("textures: budget exceeded with no unrequested resident payloads (",liveBytes," > ",resources.textureBudget," bytes)");
      resources.textureOverBudget=true;
      }
    };
  const auto deadline=ChunkResidency::Clock::now()+ChunkResidency::WorkBudget;

  // Loads in flight. Levels publish the ready ones here within a budget (publishReadyTextures); the ring rule at most
  // one a frame, through the residency's frame queue.
  std::vector<std::shared_ptr<TextureReload>> ready;
  bool publishing=std::any_of(resources.textureReloads.begin(),resources.textureReloads.end(),
                              [](const auto& reload) { return !reload->queued.expired(); });
  for(size_t i=0;i<resources.textureReloads.size();) {
    const auto reload=resources.textureReloads[i];
    try {
      if(reload->pending.valid() && reload->pending.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        auto payload=reload->pending.get();
        if(payload.level<reload->level) {
          // No tail at the level asked for: the file has none above the minimum side.
          auto& record=resources.textureRecords.at(reload->identity);
          resources.unqueueTexture(record);
          record.lowest=std::min(record.lowest,payload.level);
          resources.queueTexture(record);
          }
        reload->level=payload.level;
        reload->ready=std::move(payload.texture);
        }
      resources.flowObserve(*reload);
      if(resources.textureScreen) {
        if(!reload->ready.isEmpty() && reload->ready.uploadReady())
          ready.push_back(reload);
        }
      else if(!publishing && !reload->ready.isEmpty() && reload->queued.expired() && reload->ready.uploadReady()) {
        FrameProfile::textureEvent(FrameProfile::TextureActivity::Ready);
        publishing=true;
        if(residency==nullptr) {
          resources.publishTexture(reload);
          continue;
          }
        auto ticket=std::make_shared<int>(0);
        reload->queued=ticket;
        residency->enqueue([reload,ticket](ChunkResidency::Clock::time_point deadline) {
          if(ChunkResidency::Clock::now()>=deadline)
            return false;
          if(Resources::inst!=nullptr) {
            std::lock_guard<std::recursive_mutex> guard(Resources::inst->sync);
            const auto& reloads=Resources::inst->textureReloads;
            if(std::find(reloads.begin(),reloads.end(),reload)!=reloads.end())
              Resources::inst->publishTexture(reload);
            }
          return true;
          });
        }
      }
    catch(const std::exception& error) {
      auto& record=resources.textureRecords.at(reload->identity);
      Log::e("textures: unable to reload \"",record.source.string(),"\": ",error.what());
      resources.unqueueTexture(record);
      record.failed=true;
      record.loading=false;
      resources.queueTexture(record);
      resources.textureReloads.erase(resources.textureReloads.begin()+ptrdiff_t(i));
      continue;
      }
    ++i;
    }

  resources.publishReadyTextures(ready);
  // Levels keep up to textureLimits.loads in flight, the ring rule one.
  const size_t inFlight=resources.textureScreen ? resources.textureLimits.loads : 1;
  if(resources.textureReloads.size()<inFlight) {
    const auto now=ChunkResidency::Clock::now();
    while(!resources.textureDemotions.empty() && resources.textureDemotions.begin()->first.first<=now) {
      auto* record=resources.textureDemotions.begin()->second;
      record->demotionKey=resources.textureDemotionKey(*record);
      resources.textureDemotionLru.emplace(record->demotionKey,record);
      resources.textureDemotions.erase(resources.textureDemotions.begin());
      }
    }
  while(resources.textureReloads.size()<inFlight) {
    TextureRecord* selected=nullptr;
    // The ring rule: the nearest first. Levels: the largest shortfall in levels, then the nearest.
    const auto ring=[](const TextureRecord& record) {
      return record.pinned || record.distances.count(TextureAlwaysFull)!=0 ? uint32_t(0) :
             record.distances.empty() ? UINT32_MAX : record.distances.begin()->first;
      };
    const auto shortfall=[&](const TextureRecord& record) {
      const uint32_t resident=record.resident ? record.firstMip : std::max<uint32_t>(record.mipCount,1);
      return int64_t(resident)-int64_t(resources.wantedLevel(record));
      };
    const auto consider=[&](TextureRecord* candidate) {
      if(candidate->loading)
        return;
      if(selected==nullptr)
        selected=candidate;
      else if(!resources.textureScreen ? ring(*candidate)<ring(*selected) :
              TextureLevels::loadsBefore(shortfall(*candidate),ring(*candidate),shortfall(*selected),ring(*selected)))
        selected=candidate;
      };
    for(auto* record:resources.textureMissing)
      consider(record);
    for(auto* record:resources.texturePromotions)
      consider(record);
    bool lowering=false;
    // Above the target, unrequested textures leave first: no lowering while the LRU budget can still evict.
    if(selected==nullptr && Texture2d::liveBytes()>resources.textureTarget &&
       (resources.textureIdle.empty() || Texture2d::liveBytes()<=resources.textureBudget) &&
       std::none_of(resources.textureReloads.begin(),resources.textureReloads.end(),[](const auto& r) { return r->lowering; })) {
      // Lowering, one at a time and only under memory pressure: the ring rule's LRU or the most bytes to give back.
      for(const auto& entry:resources.textureDemotionLru)
        if(!entry.second->loading) {
          selected=entry.second;
          lowering=true;
          break;
          }
      }
    if(selected==nullptr || !resources.admitsTextureLoad(*selected,resources.wantedLevel(*selected)))
      break;
    resources.startTextureLoad(*selected,resources.wantedLevel(*selected),lowering);
    }

  liveBytes=Texture2d::liveBytes();
  size_t evictions=0;
  while(resources.textureStreaming && liveBytes>resources.textureBudget && !resources.textureIdle.empty() &&
        evictions<16 && ChunkResidency::Clock::now()<deadline) {
    auto* record=resources.textureIdle.begin()->second;
    assert(record->resident && !record->wanted());
    auto& neutral=resources.texturePlaceholders[size_t(record->kind)];
    if(neutral.isEmpty()) {
      Pixmap placeholder(1,1,TextureFormat::RGBA8);
      const std::array<uint8_t,4> color=record->kind==TextureKind::Normal ? std::array<uint8_t,4>{128,128,255,128} :
                                        record->kind==TextureKind::Orm ? std::array<uint8_t,4>{255,255,0,255} :
                                        record->kind==TextureKind::WaterVat ? std::array<uint8_t,4>{128,128,128,0} :
                                                                       std::array<uint8_t,4>{255,255,255,255};
      std::memcpy(placeholder.data(),color.data(),color.size());
      neutral=resources.dev->texture(placeholder,false);
      }
    auto replacement=neutral.shared();
    resources.unqueueTexture(*record);
    resources.retireTexture(std::move(*record->texture));
    *record->texture=std::move(replacement);
    record->resident=false;
    ++record->evictions;
    record->evictionsUnowned+=record->lastDemand==0;
    resources.notifyTextureChanged(*record);
    ++resources.texturesEvicted;
    ++evictions;
    liveBytes=Texture2d::liveBytes();
    }
  resources.updateTextureJump();
  finish();
  }

Texture2d Resources::loadTextureUncached(std::string_view name, bool forceMips) {
  LoadProbe::Vobs::Scope probe("texture_request");
  return inst->implLoadTextureUncached(name, forceMips);
  }

const Texture2d* Resources::loadTexture(std::string_view name, bool forceMips, bool pinned) {
  LoadProbe::Requests::add(2,name);
  LoadProbe::Vobs::Scope probe("texture_request");
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implLoadTexture(name,forceMips,pinned);
  }

const Texture2d* Resources::loadTexture(Tempest::Color color) {
  LoadProbe::Vobs::Scope probe("texture_request");
  if(isHeadless() || color==Color())
    return nullptr;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  auto& cache = inst->pixCache;
  auto it = cache.find(color);
  if(it!=cache.end())
    return it->second.get();

  LoadProbe::Vobs::Scope loadProbe("texture_load");
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Texture);
  uint8_t iv[4] = { uint8_t(255.f*color.r()), uint8_t(255.f*color.g()), uint8_t(255.f*color.b()), uint8_t(255.f*color.a()) };
  Pixmap p2(1,1,TextureFormat::RGBA8);
  std::memcpy(p2.data(),iv,4);

  auto t       = std::make_unique<Texture2d>(device().texture(p2));
  auto ret     = t.get();
  cache[color] = std::move(t);
  return ret;
  }

const Texture2d* Resources::loadDefaultTexture() {
  if(auto* tex = loadTexture("DEFAULT.TGA",false,false))
    return tex;
  if(isHeadless())
    return nullptr;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(inst->fbDefault.isEmpty()) {
    // Without a base: a 64x64 checker of 8x8 cells, 40 % and 60 % grey, opaque. Grey lets the light show as it
    // is, the checker reads as "no texture" at once and shows the UV, its mips average to a middle grey far away.
    Pixmap pm(64,64,TextureFormat::RGBA8);
    auto* pix = reinterpret_cast<uint8_t*>(pm.data());
    for(uint32_t y=0; y<64; ++y)
      for(uint32_t x=0; x<64; ++x) {
        const uint8_t v = ((x/8+y/8)%2==0) ? 0x66 : 0x99;
        uint8_t* p = pix + (y*64+x)*4;
        p[0] = v; p[1] = v; p[2] = v; p[3] = 255;
        }
    inst->fbDefault = device().texture(pm,true);
    }
  return &inst->fbDefault;
  }

bool Resources::hasTextureVariant(std::string_view name) {
  return name.find("_V0")!=std::string_view::npos || name.find("_C0")!=std::string_view::npos;
  }

std::string Resources::textureVariantName(std::string_view name, int32_t iv, int32_t ic) {
  std::string ret(name);
  // Preserve the original long-name fallback and first-tag substitution.
  if(name.size()>=128)
    return ret;
  if(const auto at = ret.find("_V0"); at!=std::string::npos)
    ret.replace(at+1,2,"V"+std::to_string(iv));
  if(const auto at = ret.find("_C0"); at!=std::string::npos)
    ret.replace(at+1,2,"C"+std::to_string(ic));
  return ret;
  }

const Texture2d *Resources::loadTexture(std::string_view name, int32_t iv, int32_t ic) {
  return loadMaterialAlbedo(textureVariantName(name,iv,ic));
  }

bool Resources::hasTexture(std::string_view name) const {
  if(!FileExt::hasExt(name,"TGA")) return false;
  std::string key(name.substr(0,name.size()-4));
  for(auto& c:key) c=char(std::toupper(static_cast<unsigned char>(c)));
  return hdTextures.count(key)!=0 || baseTextures.files.count(key)!=0;
  }

std::vector<const Texture2d*> Resources::loadTextureAnim(std::string_view name, bool pinned) {
  std::vector<const Texture2d*> ret;
  if(name.find("_A0")==std::string::npos &&
     name.find("_a0")==std::string::npos)
    return ret;

  for(int id=0; ; ++id) {
    size_t at = 0;
    char   buf[128]={};
    for(size_t i=0;i<name.size();++i) {
      if(i+2<name.size() && name[i]=='_' && (name[i+1]=='A' || name[i+1]=='a') && name[i+2]=='0'){
        at += size_t(std::snprintf(buf+at,sizeof(buf)-at,"_A%d",id));
        i+=2;
        } else {
        buf[at] = name[i];
        if('a'<=buf[at] && buf[at]<='z')
          buf[at] = char(buf[at]+'A'-'a');
        at++;
        }
      if(at>sizeof(buf))
        return ret;
      }
   auto t = inst->hasTexture(buf) ? loadTexture(buf,false,pinned) : nullptr;
    if(t==nullptr) {
      string_frm buf2(buf,".TGA");
      t = inst->hasTexture(buf2) ? loadTexture(buf2,false,pinned) : nullptr;
      if(t==nullptr)
        return ret;
      }
    ret.push_back(t);
    }
  }

Texture2d Resources::loadTexturePm(const Pixmap &pm) {
  LoadProbe::Vobs::Scope probe("texture_request");
  if(isHeadless())
    return Texture2d();
  LoadProbe::Vobs::Scope loadProbe("texture_load");
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Texture);
  if(pm.isEmpty()) {
    Pixmap p2(1,1,TextureFormat::R8);
    std::memset(p2.data(),0,1);
    return device().texture(p2);
    }
  return device().texture(pm);
  }

Resources::MaterialMaps Resources::loadMaterialMaps(std::string_view name) {
  if(isHeadless() || name.empty())
    return {};
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(inst->materialMaps.empty())
    return {};
  std::string key(name);
  for(auto& c:key)
    c = char(std::toupper(uint8_t(c)));
  const auto it = inst->materialMaps.find(key);
  if(it==inst->materialMaps.end())
    return {};
  const auto& files = it->second;
  MaterialMaps ret;
  ret.albedo = inst->implLoadMaterialTexture(files.albedo,TextureKind::Color,files.strand);
  ret.normal = inst->implLoadMaterialTexture(files.normal,TextureKind::Normal);
  ret.orm    = inst->implLoadMaterialTexture(files.orm,TextureKind::Orm);
  ret.scale  = files.scale;
  ret.antitileCell = files.antitileCell;
  ret.turbidity = files.turbidity;
  ret.turbidityDepth = files.turbidityDepth;
  ret.emissive = files.emissive;
  ret.projectionTile = files.projectionTile;
  if(files.fringe.tile>0) {
    ret.fringe        = files.fringe;
    ret.fringe.albedo = inst->implLoadMaterialTexture(files.fringeAlbedo,TextureKind::Color);
    ret.fringe.normal = inst->implLoadMaterialTexture(files.fringeNormal,TextureKind::Normal);
    ret.fringe.orm    = inst->implLoadMaterialTexture(files.fringeOrm,TextureKind::Orm);
    // a map that does not load: the plain projected material, with one line (Material::hasFringe)
    if(!ret.fringe.present())
      Log::e("materials: \"",name,"\": a fringe map does not load, drawn without the layer");
    }
  ret.antitile = files.antitile;
  ret.hair = files.hair;
  ret.strand = files.strand;
  ret.eye = files.eye;
  ret.skin = files.skin;
  ret.parallax = files.parallax;
  if(files.displacement.enabled()) {
    ret.displacement.params = files.displacement;
    if(files.projectionTile>0.f && files.displacement.source==Displacement::Source::OrmAlpha &&
       textureFormat(ret.orm)!=TextureFormat::DXT5) {
      Log::e("materials: \"",name,"\": projected displacement requires DXT5 for ORM alpha, drawn without displacement");
      ret.displacement = {};
      }
    if(files.displacement.source==Displacement::Source::HeightMap) {
      ret.displacement.height = inst->implLoadMaterialTexture(files.displacementHeight, TextureKind::Orm);
      if(ret.displacement.height==nullptr) {
        Log::e("materials: \"",name,"\": displacement height map does not load, drawn without displacement");
        ret.displacement = {};
        }
      }
    }
  if(files.wrinkle.on) {
    ret.wrinkle.params = files.wrinkle;
    ret.wrinkle.mask   = inst->implLoadMaterialTexture(files.wrinkleMask,TextureKind::Orm);
    ret.wrinkle.normal = inst->implLoadMaterialTexture(files.wrinkleNormal,TextureKind::Normal);
    ret.wrinkle.orm    = inst->implLoadMaterialTexture(files.wrinkleOrm,TextureKind::Orm);
    if(!ret.wrinkle.present()) {
      Log::e("materials: \"",name,"\": a wrinkle map does not load, drawn without wrinkles");
      ret.wrinkle = {};
      }
    }
  if(!files.detailNormalTex.empty() && files.detailNormalStrength>0.f) {
    ret.detailNormal.normal   = inst->implLoadMaterialTexture(files.detailNormalTex,TextureKind::Normal);
    ret.detailNormal.scale    = files.detailNormalScale;
    ret.detailNormal.strength = files.detailNormalStrength;
    if(!ret.detailNormal.present()) {
      Log::e("materials: \"",name,"\": detail_normal map does not load, drawn without detail normal");
      ret.detailNormal = {};
      }
    }
  ret.sheen = files.sheen;
  ret.foliage = files.foliage;
  ret.twoSided = files.twoSided;
  ret.grass = files.grass;
  // the meadow's layers: the record's own, or those of the grass a verge names
  if(const auto* of = files.verge.on ? inst->groundOf(files.vergeOf) : (files.ground.on ? &files : nullptr); of!=nullptr) {
    auto& l = ret.layers;
    l.sward[0] = inst->implLoadMaterialTexture(of->swardAlbedo,TextureKind::Color);
    l.sward[1] = inst->implLoadMaterialTexture(of->swardNormal,TextureKind::Normal);
    l.sward[2] = inst->implLoadMaterialTexture(of->swardOrm,TextureKind::Orm);
    l.earth[0] = inst->implLoadMaterialTexture(of->earthAlbedo,TextureKind::Color);
    l.earth[1] = inst->implLoadMaterialTexture(of->earthNormal,TextureKind::Normal);
    l.earth[2] = inst->implLoadMaterialTexture(of->earthOrm,TextureKind::Orm);
    l.ground    = of->ground;
    l.verge     = files.verge;
    l.grassBits = Grass::pack(of->grass);
    if(of->ground.carpet.on && !of->carpetSlices.empty()) {
      const size_t n = std::min(of->carpetSlices.size(), Grass::MaxCarpetSlices);
      l.carpetCount = uint8_t(n);
      for(size_t i=0; i<n; ++i) {
        l.carpetAlbedo[i] = inst->implLoadMaterialTexture(of->carpetSlices[i][0],TextureKind::Color);
        l.carpetNormal[i] = inst->implLoadMaterialTexture(of->carpetSlices[i][1],TextureKind::Normal);
        }
      if(!l.hasCarpet()) {
        Log::e("materials: \"",name,"\": a map of ground.carpet does not load, drawn without carpet");
        l.carpetAlbedo = {};
        l.carpetNormal = {};
        l.carpetCount  = 0;
        l.ground.carpet.on = false;
        }
      }
    if(files.borderTile>0) {
      l.border     = {inst->implLoadMaterialTexture(files.border[0],TextureKind::Color),
                      inst->implLoadMaterialTexture(files.border[1],TextureKind::Normal),
                      inst->implLoadMaterialTexture(files.border[2],TextureKind::Orm)};
      l.borderTile = files.borderTile;
      if(!l.hasBorder()) {
        Log::e("materials: \"",name,"\": a map of the ground's border does not load, its notches keep the ground's earth");
        l.border     = {};
        l.borderTile = 0.f;
        }
      }
    if(!l.present()) {
      Log::e("materials: \"",name,"\": a map of the ground's layers does not load, drawn without them");
      l = {};
      }
    }
  // the road's own material, beside the verge's layers or alone
  if(files.track.on) {
    auto& l = ret.layers;
    const auto triple = [&](const std::array<std::string,3>& f) {
      return Material::Layers::Maps{inst->implLoadMaterialTexture(f[0],TextureKind::Color),
                                    inst->implLoadMaterialTexture(f[1],TextureKind::Normal),
                                    inst->implLoadMaterialTexture(f[2],TextureKind::Orm)};
      };
    l.crust  = triple(files.crust);
    l.loose  = triple(files.loose);
    l.ribbon = triple(files.ribbon);
    l.track  = files.track;
    if(!l.hasTrack()) {
      Log::e("materials: \"",name,"\": a map of the track does not load, drawn without it");
      l.crust = {}; l.loose = {}; l.ribbon = {};
      l.track = {};
      }
    }
  ret.window = files.window;
  ret.water  = files.water;
  if(!files.waterFlow.empty())
    ret.waterFlow = inst->implLoadMaterialTexture(files.waterFlow, TextureKind::Orm);
  if(!files.waterVat.empty())
    ret.waterVat = inst->implLoadMaterialTexture(files.waterVat, TextureKind::WaterVat);
  ret.present = !files.grassOnly;
  ret.hasAlbedo = !files.albedo.empty();
  return ret;
  }

bool Resources::hasWaterMaterial(std::string_view name) {
  if(inst==nullptr || name.empty())
    return false;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(inst->materialMaps.empty())
    return false;
  std::string key(name);
  for(auto& c:key)
    c = char(std::toupper(uint8_t(c)));
  const auto it = inst->materialMaps.find(key);
  return it!=inst->materialMaps.end() && it->second.water.on;
  }

bool Resources::isWaterfallMaterial(std::string_view name) {
  if(inst==nullptr || name.empty())
    return false;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(inst->materialMaps.empty())
    return false;
  std::string key(name);
  for(auto& c:key)
    c = char(std::toupper(uint8_t(c)));
  const auto it = inst->materialMaps.find(key);
  return it!=inst->materialMaps.end() && it->second.water.on &&
         it->second.water.kind==WaterMaterial::Kind::Waterfall;
  }

const Texture2d* Resources::loadDecalTexture(std::string_view relPath, bool isNormal, bool isOrm, bool& outDxt5nm) {
  outDxt5nm = false;
  if(inst==nullptr || isHeadless() || relPath.empty())
    return nullptr;
  std::error_code ec;
  std::filesystem::path resolved;
  const auto roots = contentDirs();
  for(const auto& root : roots) {
    if(root.empty())
      continue;
    for(const char* sub : {"decals", "materials"}) {
      const auto cand = root / sub / relPath;
      if(std::filesystem::is_regular_file(cand, ec)) {
        resolved = cand;
        break;
        }
      }
    if(!resolved.empty())
      break;
    }
  if(resolved.empty()) {
    Log::e("decals: texture not found \"", relPath, "\"");
    return nullptr;
    }
  std::string ext = resolved.extension().string();
  for(char& c : ext)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(ext==".dds") {
    const auto kind = isNormal ? TextureKind::Normal : (isOrm ? TextureKind::Orm : TextureKind::Color);
    const auto* tex = inst->implLoadMaterialTexture(resolved.string(), kind);
    outDxt5nm = isNormal && tex!=nullptr;
    return tex;
    }
  const std::string key = "decal_img:" + resolved.string();
  if(auto it = inst->materialTextureCache.find(key); it!=inst->materialTextureCache.end())
    return it->second.get();
  std::unique_ptr<Texture2d> texture;
  try {
    Pixmap pm(resolved.string().c_str());
    if(!pm.isEmpty()) {
      if(pm.format()!=TextureFormat::RGBA8)
        pm = Pixmap(pm, TextureFormat::RGBA8);
      texture = std::make_unique<Texture2d>(device().texture(pm, true));
      }
    }
  catch(...) {
    Log::e("decals: unable to load image \"", resolved.generic_string(), "\"");
    }
  const auto* ret = texture.get();
  inst->materialTextureCache.emplace(key, std::move(texture));
  return ret;
  }

const Texture2d* Resources::loadOptionalLinearTexture(std::string_view relPath) {
  if(inst==nullptr || isHeadless() || relPath.empty())
    return nullptr;
  std::error_code ec;
  std::filesystem::path resolved;
  const auto roots = contentDirs();
  for(const auto& root : roots) {
    if(root.empty())
      continue;
    const auto cand = root / "materials" / relPath;
    if(std::filesystem::is_regular_file(cand, ec)) {
      resolved = cand;
      break;
      }
    }
  if(resolved.empty())
    return nullptr;
  std::string ext = resolved.extension().string();
  for(char& c : ext)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(ext==".dds") {
    const std::string key = "opt_lin_dds:" + resolved.string();
    if(auto it = inst->materialTextureCache.find(key); it!=inst->materialTextureCache.end())
      return it->second.get();
    std::unique_ptr<Texture2d> texture;
    try {
      // Global shader atlases (waterfalls, grass blade/flora PBR) have no mesh streaming owner: load full mip 0 pinned.
      TextureData data = decodeBaseTexture(resolved.string(), false, 0);
      if(data.pixmap.format()!=TextureFormat::DXT5 && data.pixmap.format()!=TextureFormat::DXT1) {
        Log::e("materials: unsupported linear DDS format in \"", resolved.generic_string(), "\"");
        } else {
        data.useMipmap = data.pixmap.mipCount()>1;
        data.source    = resolved.string();
        texture = std::make_unique<Texture2d>(device().texture(data.pixmap, data.useMipmap));
        inst->trackTexture(texture.get(), data, TextureKind::Orm, true);
        inst->textureRecords.at(texture.get()).sourceKind = TextureSource::Material;
        }
      }
    catch(...) {
      Log::e("materials: unable to load linear DDS \"", resolved.generic_string(), "\"");
      }
    const auto* ret = texture.get();
    inst->materialTextureCache.emplace(key, std::move(texture));
    return ret;
    }
  const std::string key = "opt_lin_img:" + resolved.string();
  if(auto it = inst->materialTextureCache.find(key); it!=inst->materialTextureCache.end())
    return it->second.get();
  std::unique_ptr<Texture2d> texture;
  try {
    Pixmap pm(resolved.string().c_str());
    if(!pm.isEmpty()) {
      if(pm.format()!=TextureFormat::RGBA8)
        pm = Pixmap(pm, TextureFormat::RGBA8);
      texture = std::make_unique<Texture2d>(device().texture(pm, true));
      }
    }
  catch(...) {
    Log::e("materials: unable to load linear texture \"", resolved.generic_string(), "\"");
    }
  const auto* ret = texture.get();
  inst->materialTextureCache.emplace(key, std::move(texture));
  return ret;
  }

Grass::Params Resources::grassParams(std::string_view name) {
  if(isHeadless() || name.empty())
    return {};
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  std::string key(name);
  for(auto& c:key)
    c = char(std::toupper(uint8_t(c)));
  const auto it = inst->materialMaps.find(key);
  return it==inst->materialMaps.end() ? Grass::Params{} : it->second.grass;
  }

const Resources::MaterialMapFiles* Resources::groundOf(const std::string& key) const {
  const auto it = materialMaps.find(key);
  return it!=materialMaps.end() && it->second.grass.on && it->second.ground.on ? &it->second : nullptr;
  }

Resources::GroundParams Resources::groundParams(std::string_view name) {
  if(isHeadless() || name.empty())
    return {};
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  std::string key(name);
  for(auto& c:key)
    c = char(std::toupper(uint8_t(c)));
  const auto it = inst->materialMaps.find(key);
  if(it==inst->materialMaps.end())
    return {};
  GroundParams ret;
  ret.ground = it->second.ground;
  // a verge of a record that is not a meadow's ground is none
  if(it->second.verge.on && inst->groundOf(it->second.vergeOf)!=nullptr) {
    ret.verge = it->second.verge;
    ret.of    = it->second.vergeOf;
    }
  return ret;
  }

const Texture2d* Resources::loadMaterialAlbedo(std::string_view name) {
  return loadMaterialAlbedo(name,loadMaterialMaps(name));
  }

const Texture2d* Resources::loadMaterialAlbedo(std::string_view name,const MaterialMaps& maps) {
  if(!maps.hasAlbedo)
    return loadTexture(name,false,false);
  // A broken replacement must not silently open the original texture.
  if(maps.albedo==nullptr)
    return &fallbackTexture();
  materialAlbedoReplaced(name);
  return maps.albedo;
  }

void Resources::rejectMaterialMaps(std::string_view name, std::string_view reason) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  std::string key(name);
  for(auto& c:key)
    c = char(std::toupper(uint8_t(c)));
  if(inst->materialMaps.erase(key)==0)
    return;
  // materialMapsPresent stays: the shaders were chosen by it
  Log::e("materials: invalid entry \"",name,"\": ",reason);
  }

void Resources::materialAlbedoReplaced(std::string_view name) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(!inst->census)
    return;
  std::string key(name);
  for(auto& c:key)
    c = char(std::toupper(uint8_t(c)));
  const auto it = inst->materialMaps.find(key);
  if(it!=inst->materialMaps.end() && !it->second.albedoReplacement.empty())
    inst->census->replaced(name,it->second.albedoReplacement);
  }

bool Resources::projectedReliefPresent() {
  return inst!=nullptr && inst->hasProjectedRelief;
  }

bool Resources::materialMapsEnabled() {
  return inst!=nullptr && inst->materialMapsPresent;
  }
