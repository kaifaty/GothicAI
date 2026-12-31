#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "sky_common.glsl"
#include "scene.glsl"
#include "clouds.glsl"

const uvec3 SKY_DITHER_TARGET_BITS = uvec3(11, 11, 10); // hardcoded for now -> adjust in future for HDR support or 6 bit monitors

layout(binding  = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 1) uniform sampler2D tLUT;
layout(binding = 2) uniform sampler2D mLUT;
layout(binding = 3) uniform sampler2D skyLUT;
layout(binding = 4) uniform sampler3D fogLut;
#if defined(SEPARABLE)
layout(binding = 5) uniform sampler3D fogLutMs;
#endif

layout(binding = 6) uniform sampler2D textureDayL0;
layout(binding = 7) uniform sampler2D textureDayL1;
layout(binding = 8) uniform sampler2D textureNightL0;
layout(binding = 9) uniform sampler2D textureNightL1;
layout(binding = 10) uniform sampler2D cloudTex;

layout(location = 0) out vec4 outColor;

vec3 inverse(vec3 pos) {
  vec4 ret = scene.viewProjectLwcInv*vec4(pos,1.0);
  return (ret.xyz/ret.w)/100.f;
  }

vec3 viewVec() {
  const vec2 uv  = gl_FragCoord.xy*scene.screenResInv;
  const vec3 pos = vec3(uv*2.0-1.0, 1.0);
  vec4 ret = scene.viewProjectInv*vec4(pos,1.0);
  return normalize(ret.xyz/ret.w - scene.camPos); //TODO: LWC
  }

vec3 atmosphere(vec3 view, vec3 sunDir) {
  const vec3  viewPos = vec3(0.0, RPlanet + scene.plPosY, 0.0);
  return textureSkyLUT(skyLUT, viewPos, view, sunDir);
  }

// debug only
vec3 transmittance(vec3 pos0, vec3 pos1) {
  const int steps = 32;

  vec3  transmittance = vec3(1.0);
  vec3  dir  = pos1-pos0;
  float dist = length(dir);
  for(int i=1; i<=steps; ++i) {
    float t      = (float(i)/steps);
    float dt     = dist/steps;
    vec3  newPos = pos0 + t*dir + vec3(0,RPlanet,0);

    const ScatteringValues sc = scatteringValues(newPos, 0);
    transmittance *= exp(-dt*sc.extinction);
    }
  return transmittance;
  }

vec3 transmittanceAprox(in vec3 pos0, in vec3 pos1) {
  vec3 dir = pos1-pos0;

  const ScatteringValues sc0 = scatteringValues(pos0 + vec3(0,RPlanet,0), 0);
  const ScatteringValues sc1 = scatteringValues(pos1 + vec3(0,RPlanet,0), 0);

  vec3  extinction = sc1.extinction;//-extinction0;
  return exp(-length(dir)*sc0.extinction);
  }

vec3 sky(vec2 uv, vec3 sunDir) {
  const vec2 inPos  = (2.0*gl_FragCoord.xy)*scene.screenResInv - 1.0;

  vec3  pos  = vec3(0,RPlanet,0);
  vec3  pos1 = inverse(vec3(inPos,1.0));
  vec3  pos0 = inverse(vec3(inPos,0));

  vec3 view  = normalize(pos1);
  vec3 lum   = atmosphere(view, sunDir);
  return lum;
  }

vec3 applyClouds(vec3 skyColor) {
  const vec2 inPos = (2.0*gl_FragCoord.xy)*scene.screenResInv - 1.0;

  float night    = scene.isNight;
  vec3  plPos    = vec3(0, RPlanet + scene.plPosY, 0);
  vec3  pos1     = inverse(vec3(inPos,1.0));
  vec3  viewDir  = normalize(pos1);
  return applyClouds(skyColor, skyLUT, plPos, scene.sunDir, viewDir, night,
                     scene.cloudsDir.xy, scene.cloudsDir.zw,
                     textureDayL1,textureDayL0, textureNightL1,textureNightL0);
  }

vec4 sampleValidCloud(vec2 uv) {
  const ivec2 sz   = textureSize(cloudTex, 0);
  const vec2  fpos = uv * vec2(sz) - 0.5;
  const ivec2 p0   = ivec2(floor(fpos));
  const vec2  fr   = clamp(fpos - vec2(p0), vec2(0.0), vec2(1.0));
  const ivec2 maxC = sz - ivec2(1);

  const vec4 s00 = texelFetch(cloudTex, clamp(p0 + ivec2(0, 0), ivec2(0), maxC), 0);
  const vec4 s10 = texelFetch(cloudTex, clamp(p0 + ivec2(1, 0), ivec2(0), maxC), 0);
  const vec4 s01 = texelFetch(cloudTex, clamp(p0 + ivec2(0, 1), ivec2(0), maxC), 0);
  const vec4 s11 = texelFetch(cloudTex, clamp(p0 + ivec2(1, 1), ivec2(0), maxC), 0);

  const float w00 = (s00.a >= 0.0) ? (1.0 - fr.x) * (1.0 - fr.y) : 0.0;
  const float w10 = (s10.a >= 0.0) ? (      fr.x) * (1.0 - fr.y) : 0.0;
  const float w01 = (s01.a >= 0.0) ? (1.0 - fr.x) * (      fr.y) : 0.0;
  const float w11 = (s11.a >= 0.0) ? (      fr.x) * (      fr.y) : 0.0;
  const float ws  = w00 + w10 + w01 + w11;
  if(ws <= 1e-5)
    return vec4(0.0, 0.0, 0.0, 1.0);
  return (s00 * w00 + s10 * w10 + s01 * w01 + s11 * w11) / ws;
  }

vec3 sampleNightStars(vec3 viewDir) {
  if(scene.isNight <= 0.001 || viewDir.y <= 0.0)
    return vec3(0.0);
  const vec3 plPos    = vec3(0, RPlanet + scene.plPosY, 0);
  const float L       = rayIntersect(plPos, viewDir, RClouds);
  if(L <= 0.0)
    return vec3(0.0);
  const vec3 cloudsAt = normalize((plPos + viewDir * L) * 0.01);
  const vec2 texc     = 2000.0 * vec2(atan(cloudsAt.z, cloudsAt.y), atan(cloudsAt.x, cloudsAt.y));
  const vec4 starTex  = texture(textureNightL0, texc * 0.6 + vec2(0.5));
  const vec3 starRgb  = srgbDecode(starTex.rgb) * 0.000016;
  const float horiz   = smoothstep(0.02, 0.22, viewDir.y);
  return starRgb * starTex.a * scene.isNight * horiz;
  }

void main() {
  const vec2 uv     = gl_FragCoord.xy*scene.screenResInv;
  const vec3 view   = viewVec();
  const vec3 sunDir = scene.sunDir;

  // accounted in additive fog later
  vec3  maxFog = textureLod(fogLut, vec3(uv, textureSize(fogLut,0).z-1), 0).rgb;
#if defined(SEPARABLE)
  maxFog += textureLod(fogLutMs, vec3(uv, textureSize(fogLut,0).z-1), 0).rgb;
#endif
  if(scene.fogQuality==0)
    maxFog = vec3(0.0);
  // Sky
  vec3  lum;
  float tr = 1.0;
  if(scene.cloudParams.w > 0.5) {
    const vec2 inPos   = (2.0 * gl_FragCoord.xy) * scene.screenResInv - 1.0;
    const vec3 viewDir = normalize(inverse(vec3(inPos, 1.0)));
    const vec3 skyCol  = sky(uv, sunDir);
    const vec4 cld     = sampleValidCloud(uv);
    vec3 stars = sampleNightStars(viewDir);
#if defined(SEPARABLE)
    // Point stars lose contrast in mist before the extended cloud layer does.
    if(textureSize(fogLutMs,0).z==128 && scene.isNight>0.0) {
      float trans = textureLod(fogLutMs,vec3(uv,1.0),0).a;
      stars *= smoothstep(0.12,0.70,trans);
      }
#endif
    // Subtract maxFog only from background sky (fog.frag scales sky fog by cld.a),
    // preventing per-channel clamping in R11G11B10UF on dark cumulus bellies and storm clouds.
    const vec3 skyBase = max(skyCol - maxFog, vec3(0.0));
    lum = (skyBase + stars) * cld.a + cld.rgb;
    } else {
    lum = sky(uv, sunDir) - maxFog;
    lum = applyClouds(lum);
    }
  lum = lum * scene.GSunIntensity;

  lum *= scene.exposure;
  lum = mix(lum,OverviewSea,scene.overview*smoothstep(0.12,0.55,-view.y));
  lum += dither(gl_FragCoord.xy, SKY_DITHER_TARGET_BITS);
  outColor = vec4(lum, tr);
  }
