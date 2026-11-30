#ifndef TONEMAPPING_GLSL
#define TONEMAPPING_GLSL

#include "common.glsl"

vec3 jodieReinhardTonemapInv(vec3 c) {
  // rgb / (1 - lum(rgb))
  float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
  return c / max(1.0 / 32768.0, 1.0 - lum);
  }

vec3 jodieReinhardTonemap(vec3 c){
  // From: https://www.shadertoy.com/view/tdSXzD
  float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
  vec3 tc = c / (c + 1.0);
  return mix(c / (l + 1.0), tc, tc);
  }

vec3 acesTonemap(vec3 x) {
  const float a = 2.51;
  const float b = 0.03;
  const float c = 2.43;
  const float d = 0.59;
  const float e = 0.14;
  return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
  }

vec3 acesTonemapInv(vec3 x) {
  // Narkowicz 2015, "ACES Filmic Tone Mapping Curve"
  const float a = 2.51;
  const float b = 0.03;
  const float c = 2.43;
  const float d = 0.59;
  const float e = 0.14;
  return (-0.59 * x + 0.03 - sqrt(-1.0127 * x*x + 1.3702 * x + 0.0009)) / (2.0 * (2.43*x - 2.51));
  }

vec3 textureEmmisive(vec3 rgb) {
  const vec3 linear = srgbDecode(rgb);
  return acesTonemapInv(linear) * 3.0;
  }

vec3 textureAlbedo(vec3 rgb) {
  // return vec3(0.58, 0.49, 0.46); // brick
  // return vec3(0.26, 0.11, 0.06); // brick2
  // return vec3(0.52, 0.41, 0.36); // wood
  // return vec3(0.48, 0.53, 0.30); // grass
  // return vec3(0.44, 0.39, 0.23); // sand
  // return vec3(0.9);
  // return acesTonemapInv(linear*0.8);
  // return acesTonemapInv(linear*0.78+0.001);

  // HACK: need to preserve look-and-fill of original graphics
  const vec3 linear = srgbDecode(rgb);
  return acesTonemapInv(linear*0.78+0.001)*5.0; // adjusted to have 'realistic' albedo values
  }

vec3 agxDefaultContrastApprox(vec3 x) {
  const vec3 x2 = x * x;
  const vec3 x4 = x2 * x2;
  return + 15.5   * x4 * x2
         - 40.14  * x4 * x
         + 31.96  * x4
         - 6.868  * x2 * x
         + 0.4298 * x2
         + 0.1191 * x
         - 0.00232;
  }

// Blender 4.0 / Three.js AgX (Troy Sobotka / EaryChow): Linear sRGB -> Rec.2020 -> AgX inset ->
// log2 [-12.47393, 4.026069] -> sigmoid -> ASC-CDL look -> AgX outset -> EOTF 2.2 -> Linear sRGB.
vec3 agxTonemap(vec3 color, float exposure, float power, float saturation) {
  const mat3 LinearSrgbToRec2020 = mat3(
      vec3( 0.6274039, 0.0690973, 0.0163914),
      vec3( 0.3292830, 0.9195404, 0.0880133),
      vec3( 0.0433131, 0.0113623, 0.8955953));
  const mat3 LinearRec2020ToSrgb = mat3(
      vec3( 1.6604910, -0.1245505, -0.0181508),
      vec3(-0.5876411,  1.1328999, -0.1005789),
      vec3(-0.0728499, -0.0083494,  1.1187297));
  const mat3 AgXInset = mat3(
      vec3(0.856627153315983,  0.137318972929847,  0.11189821299995  ),
      vec3(0.0951212405381588, 0.761241990602591,  0.0767994186031903),
      vec3(0.0482516061458583, 0.101439036467562,  0.811302368396859 ));
  const mat3 AgXOutset = mat3(
      vec3( 1.1271005818144368,  -0.1413297634984383,  -0.14132976349843826),
      vec3(-0.11060664309660323,  1.157823702216272,   -0.11060664309660294),
      vec3(-0.016493938717834573,-0.016493938717834257, 1.2519364065950405 ));
  const float MinEv = -12.47393;
  const float MaxEv =   4.026069;

  vec3 v = max(color * exposure, vec3(0.0));
  v = AgXInset * (LinearSrgbToRec2020 * v);
  v = clamp(log2(max(v, vec3(1e-10))), MinEv, MaxEv);
  v = (v - MinEv) / (MaxEv - MinEv);
  v = agxDefaultContrastApprox(v);

  if(power != 1.0 || saturation != 1.0) {
    float luma = dot(v, vec3(0.2627, 0.6780, 0.0593));
    v    = pow(max(v, vec3(0.0)), vec3(power));
    luma = pow(max(luma, 0.0), power);
    v    = vec3(luma) + saturation * (v - vec3(luma));
    }

  v = AgXOutset * v;
  v = pow(max(v, vec3(0.0)), vec3(2.2));
  v = LinearRec2020ToSrgb * v;
  return clamp(v, 0.0, 1.0);
  }

// Khronos PBR Neutral tone mapper (linear sRGB -> linear sRGB [0, 1]).
vec3 pbrNeutralTonemap(vec3 color) {
  const float StartCompression = 0.8 - 0.04;
  const float Desaturation     = 0.15;

  color = max(color, vec3(0.0));
  const float x      = min(color.r, min(color.g, color.b));
  const float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
  color -= offset;

  const float peak = max(color.r, max(color.g, color.b));
  if(peak < StartCompression)
    return clamp(color, 0.0, 1.0);

  const float d       = 1.0 - StartCompression;
  const float newPeak = 1.0 - d * d / (peak + d - StartCompression);
  color *= newPeak / peak;

  const float g = 1.0 - 1.0 / (Desaturation * (peak - newPeak) + 1.0);
  return clamp(mix(color, vec3(newPeak), g), 0.0, 1.0);
  }

const uint TonemapAces       = 0u;
const uint TonemapAgx        = 1u;
const uint TonemapAgxBase    = 2u;
const uint TonemapPbrNeutral = 3u;

struct VideoSettings {
  float brightness;
  float contrast;
  float gamma;
  float mulExposure;
  uint  tonemapMode;
  float agxExposure;
  float agxPower;
  float agxSaturation;
  vec4  gradeBalance;    // rgb: linear white balance/gain, a: vibrance
  vec4  gradeShadows;    // rgb: shadow tint multiplier, a: shadow pivot luma
  vec4  gradeHighlights; // rgb: highlight tint multiplier, a: vignette strength
  vec4  gradeScreen;     // xy: invScreenRes, zw: reserved
  };

vec3 applyColorGradingPre(vec3 color, const VideoSettings s) {
  color *= s.gradeBalance.rgb;

  const float luma  = dot(color, vec3(0.2126, 0.7152, 0.0722));
  const float pivot = max(s.gradeShadows.a, 0.01);
  const float shW   = 1.0 - smoothstep(0.0, pivot, luma);
  const float hiW   = smoothstep(pivot, pivot * 4.5, luma);
  const vec3  tint  = mix(vec3(1.0), s.gradeShadows.rgb, shW) *
                      mix(vec3(1.0), s.gradeHighlights.rgb, hiW);
  color *= tint;

  const float vib = s.gradeBalance.a;
  if(vib != 0.0) {
    const float mx  = max(color.r, max(color.g, color.b));
    const float mn  = min(color.r, min(color.g, color.b));
    const float sat = (mx > 1e-5) ? (mx - mn) / mx : 0.0;
    const float l2  = dot(color, vec3(0.2126, 0.7152, 0.0722));
    const float fac = 1.0 + vib * (1.0 - sat);
    color = max(vec3(l2) + (color - vec3(l2)) * fac, vec3(0.0));
    }
  return color;
  }

vec3 applyVignette(vec3 color, vec2 screenUv, float strength) {
  if(strength <= 0.0)
    return color;
  const vec2  d  = (screenUv - vec2(0.5)) * 1.41421356;
  const float r2 = dot(d, d);
  const float v  = max(1.0 - strength * smoothstep(0.25, 1.35, r2), 0.0);
  return color * v;
  }

vec3 gameTonemap(vec3 color, const VideoSettings s, vec2 screenUv) {
  color *= s.mulExposure;

  // Brightness & Contrast
  color = max(vec3(0), color + vec3(s.brightness));
  color = color * vec3(s.contrast);

  // Scene-referred color grading (white balance, split-tone shadows/highlights, selective vibrance)
  color = applyColorGradingPre(color, s);

  // Tonemapping
  if(s.tonemapMode==TonemapAgx || s.tonemapMode==TonemapAgxBase)
    color = agxTonemap(color, s.agxExposure, s.agxPower, s.agxSaturation);
  else if(s.tonemapMode==TonemapPbrNeutral)
    color = pbrNeutralTonemap(color);
  else
    color = acesTonemap(color);

  // Subtle optical vignette in linear display-referred space
  color = applyVignette(color, screenUv, s.gradeHighlights.a);

  // Gamma
  //color = srgbEncode(color);
  color = pow(max(color, vec3(0.0)), vec3(s.gamma));

  return color;
  }

vec3 gameTonemap(vec3 color, const VideoSettings s) {
  return gameTonemap(color, s, vec2(0.5));
  }

#endif
