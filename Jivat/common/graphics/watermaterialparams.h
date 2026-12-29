#pragma once

#include <array>
#include <cstdint>

namespace WaterMaterial {

enum class Kind : uint8_t {
  None = 0,
  Sea,
  Lake,
  Stream,
  Swamp,
  Waterfall,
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

}
