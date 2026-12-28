#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

// Water and waterfall material parameters (reports/engine/2026-12-waterfall-st-flip):
// the `water` object in materials.json.
// - kind: "sea" | "lake" | "stream" | "swamp" | "waterfall"
// - flow: optional DDS DXT5 map (RG = UV velocity [0..1 -> -1..1], B = foam density, A = thickness / soft-edge)
// - JIVAT_WATER_V2=0 or [INTERNAL] waterV2=0 turns the new water/waterfall path off and restores legacy behaviour.
namespace WaterMaterial {

enum class Kind : uint8_t {
  None = 0,
  Sea,
  Lake,
  Stream,
  Swamp,
  Waterfall,
  };

enum GpuFlags : uint32_t {
  WF_HAS_FLOW   = 1u << 0,
  WF_WATERFALL  = 1u << 1,
  WF_STREAM     = 1u << 2,
  WF_HAS_NORMAL = 1u << 3,
  WF_HAS_VAT    = 1u << 4,
  };

struct Params final {
  bool                 on                = false;
  Kind                 kind              = Kind::None;
  float                flowSpeed         = 1.0f;   // dual-phase flow cycle speed (cycles/s)
  float                flowDistort       = 0.25f;  // UV shift amplitude along flow.rg
  float                detailUvScale     = 1.0f;   // tiling scale for detail normal/foam over [0..1] flow UV
  float                softEdgeCm        = 0.0f;   // depth fade distance against scene geometry (cm); default 40 for waterfall
  float                waveScale         = 1.0f;   // multiplier on wave amplitude; 0 disables waves (bypasses amplitudeMin)
  float                foamStrength      = 0.8f;   // foam brightness / coverage weight
  float                roughness         = 0.45f;  // GGX sun glint roughness
  float                indoorSkyVis      = 1.0f;   // 0..1 sky reflection visibility (caves / indoors)
  std::array<float,3>  absorption        = {4.0f, 2.0f, 1.0f}; // Beer-Lambert RGB extinction weights
  float                absorptionDepthCm = 5000.0f;            // extinction distance scale (cm; vanilla = 5000)
  float                refraction        = 0.10f;  // screen-space normal refraction strength
  float                opacity           = 0.85f;  // base core opacity for waterfalls
  float                curlWarp          = 0.0f;   // 2-octave curl/domain-warp UV distortion for waterfalls [0..2]
  float                boilHeightCm      = 0.0f;   // 3D plunge-pool boil dome & radial wave amplitude (cm) [0..250]
  float                foamScatter       = 0.0f;   // multiple light scattering in shadowed water foam [0..1]
  float                vatScaleCm        = 0.0f;   // max +/- displacement encoded in RGBA16 VAT atlas (cm) [0..500]
  float                vatFps            = 24.0f;  // playback frame rate for 64-frame looping VAT atlas [0..120]

  bool operator==(const Params&) const = default;
  };

// Must match `struct WaterParams` in Jivat/shader/scene.glsl (std430, 80 bytes).
struct GpuParams final {
  float    flowSpeed         = 0.f;
  float    flowDistort       = 0.f;
  float    detailUvScale     = 1.f;
  float    softEdgeCm        = 0.f;

  float    waveScale         = 1.f;
  float    foamStrength      = 0.f;
  float    roughness         = 0.45f;
  float    indoorSkyVis      = 1.f;

  float    absorptionR       = 4.f;
  float    absorptionG       = 2.f;
  float    absorptionB       = 1.f;
  float    absorptionDepthCm = 5000.f;

  float    refraction        = 0.10f;
  float    opacity           = 0.85f;
  uint32_t flags             = 0;
  float    curlWarp          = 0.f;

  float    boilHeightCm      = 0.f;
  float    foamScatter       = 0.f;
  float    vatScaleCm        = 0.f;
  float    vatFps            = 0.f;
  };
static_assert(sizeof(GpuParams)==80);

inline Params defaultWaterfall() {
  Params p;
  p.on            = true;
  p.kind          = Kind::Waterfall;
  p.flowSpeed     = 0.0f;  // vanilla OWODWFALL_WATERFALL_01 uses UV scroll + frame anim until flowmap is supplied
  p.flowDistort   = 0.0f;
  p.detailUvScale = 1.0f;
  p.softEdgeCm    = 40.0f;
  p.waveScale     = 0.0f;
  p.foamStrength  = 0.85f;
  p.roughness     = 0.25f;
  p.indoorSkyVis  = 1.0f;
  p.refraction    = 0.06f;
  p.opacity       = 0.85f;
  return p;
  }

inline GpuParams packGpu(const Params& p, bool hasNormal, bool hasFlow, bool hasVat = false) {
  GpuParams g;
  if(!p.on)
    return g;
  g.flowSpeed         = p.flowSpeed;
  g.flowDistort       = p.flowDistort;
  g.detailUvScale     = p.detailUvScale;
  g.softEdgeCm        = p.softEdgeCm;
  g.waveScale         = p.waveScale;
  g.foamStrength      = p.foamStrength;
  g.roughness         = p.roughness;
  g.indoorSkyVis      = p.indoorSkyVis;
  g.absorptionR       = p.absorption[0];
  g.absorptionG       = p.absorption[1];
  g.absorptionB       = p.absorption[2];
  g.absorptionDepthCm = p.absorptionDepthCm;
  g.refraction        = p.refraction;
  g.opacity           = p.opacity;
  g.curlWarp          = p.curlWarp;
  g.boilHeightCm      = p.boilHeightCm;
  g.foamScatter       = p.foamScatter;
  if(hasFlow)
    g.flags |= WF_HAS_FLOW;
  if(p.kind==Kind::Waterfall)
    g.flags |= WF_WATERFALL;
  if(p.kind==Kind::Stream)
    g.flags |= WF_STREAM;
  if(hasNormal)
    g.flags |= WF_HAS_NORMAL;
  if(hasVat && p.vatScaleCm>0.f) {
    g.flags     |= WF_HAS_VAT;
    g.vatScaleCm = p.vatScaleCm;
    g.vatFps     = p.vatFps;
    }
  return g;
  }

// Global Water V2 switch: JIVAT_WATER_V2=0|1 overrides [INTERNAL] waterV2 (default 1).
struct SwitchState final {
  bool setting  = true;
  int  override = -1; // -1: none, 0: forced off, 1: forced on
  };

inline SwitchState& switchState() {
  static SwitchState s;
  return s;
  }

inline void syncSetting(bool on) {
  switchState().setting = on;
  }

inline void setEnabled(bool on) {
  switchState().override = on ? 1 : 0;
  }

inline void clearOverride() {
  switchState().override = -1;
  }

inline bool enabled() {
  const auto& s = switchState();
  if(s.override>=0)
    return s.override!=0;
  if(const char* e = std::getenv("JIVAT_WATER_V2"))
    return std::string_view(e)!="0";
  return s.setting;
  }

// Parse `water` JSON object from materials.json. Returns false on invalid type or out-of-range value.
// `flowPath` receives `"flow"` (DDS) and `vatPath` receives `"vat"` (lossless PNG/DDS) if specified.
template<class Value, class PathFn, class VatPathFn>
bool parse(const Value& v, Params& out, std::string& flowPath, std::string& vatPath,
           PathFn&& parsePath, VatPathFn&& parseVatPath) {
  if(!v.IsObject())
    return false;
  Params p;
  p.on = true;

  if(const auto k = v.FindMember("kind"); k!=v.MemberEnd()) {
    if(!k->value.IsString())
      return false;
    const std::string_view sv(k->value.GetString(), k->value.GetStringLength());
    if(sv=="sea")
      p.kind = Kind::Sea;
    else if(sv=="lake")
      p.kind = Kind::Lake;
    else if(sv=="stream")
      p.kind = Kind::Stream;
    else if(sv=="swamp")
      p.kind = Kind::Swamp;
    else if(sv=="waterfall")
      p.kind = Kind::Waterfall;
    else
      return false;
    }

  // Kind-specific defaults before reading explicit overrides
  if(p.kind==Kind::Waterfall) {
    p.softEdgeCm = 40.0f;
    p.waveScale  = 0.0f;
    p.roughness  = 0.25f;
    p.refraction = 0.06f;
    p.opacity    = 0.85f;
    } else if(p.kind==Kind::Stream) {
    p.waveScale  = 0.0f;
    p.roughness  = 0.30f;
    } else if(p.kind==Kind::Swamp) {
    p.waveScale  = 0.15f;
    p.roughness  = 0.35f;
    }

  auto number = [&](const char* field, float& dst, double min, double max) {
    const auto it = v.FindMember(field);
    if(it==v.MemberEnd())
      return true;
    if(!it->value.IsNumber())
      return false;
    const double x = it->value.GetDouble();
    if(!std::isfinite(x) || x<min || x>max)
      return false;
    dst = float(x);
    return true;
    };

  if(!number("flow_speed",          p.flowSpeed,         0.0, 50.0)   ||
     !number("flow_distort",        p.flowDistort,       0.0, 4.0)    ||
     !number("detail_uv_scale",     p.detailUvScale,     0.01, 512.0) ||
     !number("soft_edge_cm",        p.softEdgeCm,        0.0, 500.0)  ||
     !number("wave_scale",          p.waveScale,         0.0, 10.0)   ||
     !number("foam_strength",       p.foamStrength,      0.0, 4.0)    ||
     !number("roughness",           p.roughness,         0.02, 1.0)   ||
     !number("indoor_sky_vis",      p.indoorSkyVis,      0.0, 1.0)    ||
     !number("absorption_depth_cm", p.absorptionDepthCm, 1.0, 1e6)    ||
     !number("refraction",          p.refraction,        0.0, 1.0)    ||
     !number("opacity",             p.opacity,           0.0, 1.0)    ||
     !number("curl_warp",           p.curlWarp,          0.0, 2.0)    ||
     !number("boil_height_cm",      p.boilHeightCm,      0.0, 250.0)  ||
     !number("foam_scatter",        p.foamScatter,       0.0, 1.0)    ||
     !number("vat_scale_cm",        p.vatScaleCm,        0.0, 500.0)  ||
     !number("vat_fps",             p.vatFps,            0.0, 120.0))
    return false;

  if(const auto ab = v.FindMember("absorption"); ab!=v.MemberEnd()) {
    if(!ab->value.IsArray() || ab->value.Size()!=3)
      return false;
    for(uint32_t i=0; i<3; ++i) {
      if(!ab->value[i].IsNumber())
        return false;
      const double x = ab->value[i].GetDouble();
      if(!std::isfinite(x) || x<0.0 || x>100.0)
        return false;
      p.absorption[i] = float(x);
      }
    }

  if(!parsePath(v, "flow", flowPath))
    return false;
  if(!parseVatPath(v, "vat", vatPath))
    return false;

  out = p;
  return true;
  }

template<class Value, class PathFn>
bool parse(const Value& v, Params& out, std::string& flowPath, PathFn&& parsePath) {
  std::string ignoredVat;
  return parse(v, out, flowPath, ignoredVat, parsePath, parsePath);
  }

}
