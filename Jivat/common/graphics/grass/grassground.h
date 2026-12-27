#pragma once

#include <cmath>
#include <cstdint>

// The meadow's own ground (reports/engine/2026-11-14-meadow-ground): the `ground` field of a texture's record with
// `grass` - two layers by world position, the sward under the grass and the earth where it is bare - and the
// `verge` field of the ground beside it (a road): the strip along their border takes the meadow's layers, the
// sward comes onto it in tongues. Where the sward lies is one rule for the blades and for the ground's shader:
// grasscover.h; the border itself: grassborder.h. Both work with bindless textures only (six maps); without them
// the ground stays as it is without the fields.
namespace Grass {

constexpr size_t MaxCarpetSlices = 8;

// Near volumetric carpet under the grass blades (reports/engine/2026-12-07-grass-carpet): N horizontal height
// slabs raymarched front-to-back in grass_layers.glsl within ~10 m of the camera.
struct Carpet final {
  bool    on    = false;
  float   tile  = 2.f;   // metres of the world per repeat
  float   depth = 6.f;   // cm: total vertical thickness of the stack of slices
  uint8_t count = 0;     // number of slices: slice 0 opaque floor, slices 1..count-1 translucent RGBA
  bool    operator==(const Carpet&) const = default;
  };

struct Ground final {
  bool   on        = false;
  float  swardTile = 4.f;   // metres of the world per repeat
  float  earthTile = 2.f;
  float  far       = 5.3f;  // the sward's colour is taken once more at a tile this much larger, from afar; 0: not
  Carpet carpet;
  bool   operator==(const Ground&) const = default;
  };

// Pack into BucketGpu::dispParams under BK2_CARPET (32 bits):
//   bits  0..2 : offset of slice 0 from fringeTex (0..7)
//   bits  3..5 : slice count - 1 (0..7 -> 1..8 slices)
//   bits  6..15: depth in 0.05 cm units (0..51.15 cm)
//   bits 16..31: tile in 0.5 cm units (0.5..32767.5 cm)
inline uint32_t packCarpet(uint32_t offset, const Carpet& c) {
  if(!c.on || c.count<2 || c.count>MaxCarpetSlices || offset>7u)
    return 0u;
  const uint32_t cnt   = uint32_t(c.count - 1u) & 7u;
  const uint32_t depth = uint32_t(std::lround(std::fmax(0.f, std::fmin(c.depth*20.f, 1023.f)))) & 1023u;
  const uint32_t tile  = uint32_t(std::lround(std::fmax(1.f, std::fmin(c.tile*200.f, 65535.f)))) & 65535u;
  return (offset & 7u) | (cnt << 3) | (depth << 6) | (tile << 16);
  }

struct Verge final {
  bool  on     = false;
  float reach  = 90.f;     // cm: the tongues of the sward come this far over the border
  float margin = 50.f;     // cm: the strip of the road where the meadow's layers lie in place of its paint
  bool  operator==(const Verge&) const = default;
  };

constexpr float MaxReach  = 120.f;
constexpr float MaxMargin = 100.f;

// The numbers of `ground`; its six maps are the record's reader's. False on a value of a wrong type or range.
// Value: rapidjson's
template<class Value>
bool parse(const Value& v, Ground& out) {
  if(!v.IsObject())
    return false;
  Ground g;
  g.on = true;
  auto tile = [&](const char* layer, float& dst) {
    const auto l = v.FindMember(layer);
    if(l==v.MemberEnd() || !l->value.IsObject())
      return false;
    const auto it = l->value.FindMember("tile_m");
    if(it==l->value.MemberEnd())
      return true;
    if(!it->value.IsNumber())
      return false;
    const double x = it->value.GetDouble();
    if(!(x>=0.25) || !(x<=64))
      return false;
    dst = float(x);
    return true;
    };
  if(!tile("sward",g.swardTile) || !tile("earth",g.earthTile))
    return false;
  if(const auto it = v.FindMember("far"); it!=v.MemberEnd()) {
    if(!it->value.IsNumber())
      return false;
    const double x = it->value.GetDouble();
    if(!(x==0 || (x>=2 && x<=16)))
      return false;
    g.far = float(x);
    }
  if(const auto it = v.FindMember("carpet"); it!=v.MemberEnd()) {
    if(!it->value.IsObject())
      return false;
    const auto& cv = it->value;
    Carpet c;
    c.on = true;
    if(const auto t = cv.FindMember("tile_m"); t!=cv.MemberEnd()) {
      if(!t->value.IsNumber())
        return false;
      const double x = t->value.GetDouble();
      if(!(x>=0.25) || !(x<=64))
        return false;
      c.tile = float(x);
      }
    if(const auto d = cv.FindMember("depth_cm"); d!=cv.MemberEnd()) {
      if(!d->value.IsNumber())
        return false;
      const double x = d->value.GetDouble();
      if(!(x>=0.5) || !(x<=30.0))
        return false;
      c.depth = float(x);
      }
    const auto s = cv.FindMember("slices");
    if(s==cv.MemberEnd() || !s->value.IsArray() || s->value.Size()<2 || s->value.Size()>MaxCarpetSlices)
      return false;
    c.count = uint8_t(s->value.Size());
    g.carpet = c;
    }
  out = g;
  return true;
  }

// The numbers of `verge`; `of` is the record's reader's
template<class Value>
bool parse(const Value& v, Verge& out) {
  if(!v.IsObject())
    return false;
  Verge g;
  g.on = true;
  auto number = [&](const char* field, float& dst, double max) {
    const auto it = v.FindMember(field);
    if(it==v.MemberEnd())
      return true;
    if(!it->value.IsNumber())
      return false;
    const double x = it->value.GetDouble();
    if(!(x>=0) || !(x<=max))
      return false;
    dst = float(x);
    return true;
    };
  if(!number("reach",g.reach,MaxReach) || !number("margin",g.margin,MaxMargin))
    return false;
  out = g;
  return true;
  }

}
