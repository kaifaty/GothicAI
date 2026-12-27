#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable
#extension GL_EXT_control_flow_attributes : enable

#if defined(VIRTUAL_SHADOW)
#include "virtual_shadow/vsm_common.glsl"
#endif

#include "sky_common.glsl"
#include "scene.glsl"
#if !defined(GL_COMPUTE_SHADER)
#include "sky/night_fog.glsl"
#include "sky/cloud_shadow.glsl"
#endif

#if defined(GL_COMPUTE_SHADER)
layout(local_size_x = 1*8, local_size_y = 2*8) in;
const uint NumThreads = gl_WorkGroupSize.x*gl_WorkGroupSize.y*gl_WorkGroupSize.z;
vec2 inPos;
#else
vec2 inPos;
layout(location = 0) out vec4 outColor;
#endif

#if defined(GL_COMPUTE_SHADER)
// none
#else
layout(binding = 0) uniform sampler3D fogLut;
layout(binding = 1) uniform sampler3D fogLutMs;
layout(binding = 6) uniform sampler2D cloudTex;
layout(binding = 7) uniform sampler2D cloudWeatherTex;
#endif

layout(binding = 2) uniform sampler2D depth;

layout(binding = 3, std140) uniform UboScene {
  SceneDesc scene;
  };

vec3 inverse(vec3 pos) {
  vec4 ret = scene.viewProjectInv*vec4(pos,1.0);
  return (ret.xyz/ret.w)/100.f;
  }

#if defined(VOLUMETRIC) && defined(GL_COMPUTE_SHADER)
layout(push_constant) uniform Mask { int words; } mask;
layout(binding = 4, r32ui) uniform writeonly restrict uimage2D occlusionLut;
#elif defined(VOLUMETRIC)
layout(binding = 4, r32ui) uniform readonly  restrict uimage2D occlusionLut;
#endif

#if defined(VOLUMETRIC) && !defined(VIRTUAL_SHADOW) && !defined(SHADOW_EMPTY) && defined(GL_COMPUTE_SHADER)
layout(binding = 5) uniform sampler2D textureSm1;
#endif

#if defined(VOLUMETRIC) && defined(VIRTUAL_SHADOW) && defined(GL_COMPUTE_SHADER)
layout(binding = 5) uniform utexture3D pageTbl;
layout(binding = 6) uniform texture2D  pageData;
#endif

#if defined(GL_COMPUTE_SHADER)
uvec2 invocationID = gl_GlobalInvocationID.xy;
#endif

float interleavedGradientNoise() {
#if defined(GL_COMPUTE_SHADER)
  return interleavedGradientNoise(invocationID.xy);
#else
  return interleavedGradientNoise(gl_FragCoord.xy);
#endif
  }

#if defined(VOLUMETRIC) && defined(GL_COMPUTE_SHADER)
float shadowSample(in sampler2D shadowMap, vec2 shPos) {
  shPos.xy = shPos.xy*vec2(0.5)+vec2(0.5);
  return textureLod(shadowMap,shPos,0).r;
  }

bool calcShadow(vec3 shPos) {
#if defined(SHADOW_EMPTY)
  // the frame cleared the map and drew nothing into it (sun below Camera::minShadowY): every texel is 0
  const float sh = 0.0;
#else
  float sh = shadowSample(textureSm1,shPos.xy);
#endif
  return sh < shPos.z;
  }

bool shadowFactor(vec4 shPos) {
  if(abs(shPos.x)>=shPos.w || abs(shPos.y)>=shPos.w)
    return true;
  return calcShadow(shPos.xyz/shPos.w);
  }
#else
bool shadowFactor(vec4 shPos) {
  return true;
  }
#endif

vec3 project(mat4 m, vec3 pos) {
  vec4 p = m*vec4(pos,1);
  return p.xyz/p.w;
  }

#if !defined(GL_COMPUTE_SHADER)
// Volumetric cloud god-rays (crepuscular shafts): modulate sunlit air along [dist0M, dist1M] by cloud transmittance.
// Uses 1 IGN-jittered tap for short segments and 2 taps for long runs (TAA smooths noise, ~0.03 ms at 1440p).
float evalCloudShaftFactor(vec3 viewDir, float dist0M, float dist1M, float ign) {
  if(scene.cloudParams.w < 0.5 || scene.sunDir.y <= 0.01 || dist1M <= 40.0)
    return 1.0;
  float vis;
  if(dist1M - dist0M > 280.0) {
    const vec3 w0 = scene.camPos + viewDir * (mix(dist0M, dist1M, ign * 0.5) * 100.0);
    const vec3 w1 = scene.camPos + viewDir * (mix(dist0M, dist1M, 0.5 + ign * 0.5) * 100.0);
    vis = 0.5 * (evalCloudShadow(w0, scene.sunDir, scene.cloudParams, scene.cloudWind, cloudWeatherTex) +
                 evalCloudShadow(w1, scene.sunDir, scene.cloudParams, scene.cloudWind, cloudWeatherTex));
    } else {
    const vec3 w0 = scene.camPos + viewDir * (mix(dist0M, dist1M, ign) * 100.0);
    vis = evalCloudShadow(w0, scene.sunDir, scene.cloudParams, scene.cloudWind, cloudWeatherTex);
    }
  const float sunAlign   = pow(max(dot(viewDir, scene.sunDir), 0.0), 4.0) * smoothstep(0.01, 0.18, scene.sunDir.y);
  const float shaftBoost = 1.0 + sunAlign * 0.55 * smoothstep(0.45, 0.95, vis);
  return vis * shaftBoost;
  }
#endif

#if defined(VOLUMETRIC)
vec4 fog(vec2 uv, float z) {
#if defined(GL_COMPUTE_SHADER)
  const int words = mask.words;
#else
  const int words = textureSize(fogLut,0).z==128 ? 2 : 1;
#endif
  const int steps = 32*words;
  const float noise    = interleavedGradientNoise()/steps;

  const vec3  pos0     = project(scene.viewProjectLwcInv, vec3(inPos,dFogMin));
  const vec3  pos1     = project(scene.viewProjectLwcInv, vec3(inPos,dFogMax));
  const vec3  posz     = project(scene.viewProjectLwcInv, vec3(inPos,z));

#if defined(VIRTUAL_SHADOW)
  const vec4  shPos0   = scene.viewVirtualShadowLwc*vec4(pos0, 1);
  const vec4  shPos1   = scene.viewVirtualShadowLwc*vec4(posz, 1);
#else
  const vec4  shPos0   = scene.viewShadowLwc[1]*vec4(pos0, 1);
  const vec4  shPos1   = scene.viewShadowLwc[1]*vec4(posz, 1);
#endif

  const vec3  ray      = pos1.xyz - pos0.xyz;
  const float dist     = length(ray)*0.01;       // meters
  const float distZ    = length(posz-pos0)*0.01; // meters

  // float d    = (dZ-d0)/(d1-d0);
  // return vec4(debugColors[min(int(d*textureSize(fogLut,0).z), textureSize(fogLut,0).z-1)%MAX_DEBUG_COLORS], 1);

#if defined(GL_COMPUTE_SHADER)
  uvec2 occlusion = uvec2(0);
#if defined(SHADOW_EMPTY)
  // The cleared depth is zero. Inside the map, positive z passes the
  // comparison, and outside it the sample is lit unconditionally. Only
  // the 64-tap pattern keeps every jittered sample between the endpoints.
  if(words==2 && min(shPos0.z,shPos1.z)>0.0) {
    occlusion = uvec2(0xffffffffu);
    } else
#endif
  {
    [[dont_unroll]]
    for(uint i=0; i<steps; ++i) {
      float t      = (i+(words==2 ? 0.0 : 0.5))/float(steps);
      vec4  shPos  = mix(shPos0,shPos1,t+noise);
      bool  shadow = shadowFactor(shPos);
      occlusion[i/32u] |= uint(shadow) << (i%32u);
      }
  }
#else
  vec3  scatteredLight = vec3(0.0);
  vec4  prevVal        = vec4(0.0); //textureLod(fogLut, vec3(uv,0), 0);
#if defined(FOG_SKY_VIS)
  // the multiple scattering of the steps in the sun's shadow (Д4 below); read only there and only when the camera
  // has a roof over it at all
  const bool skyVisOn  = scene.fogSkyVis<1.0;
  vec3  msDark         = vec3(0.0);
  float prevDd         = 0.0;
  float msAtDd         = 0.0;       // the last read of the LUT: at this depth, faded in
  vec3  msAt           = vec3(0.0); // (0 at the camera: the fade-in is 0 there)
#endif
#endif

#if defined(GL_COMPUTE_SHADER)
  for(int w=0; w<words; ++w)
    imageStore(occlusionLut, ivec2(invocationID.xy)+ivec2(0,w*imageSize(occlusionLut).y/words), uvec4(occlusion[w]));
  return vec4(0);
#else
  // every bit = one sample of shadowmap; a LUT texel covers occlusionRatio pixels (halfResAoFog)
  const ivec2 occlusionSize  = imageSize(occlusionLut)/ivec2(1,words);
  const ivec2 occlusionRatio = (textureSize(depth,0) + occlusionSize - 1)/occlusionSize;
  const ivec2 coord          = ivec2(gl_FragCoord.xy)/occlusionRatio;
  uvec2 bits = uvec2(imageLoad(occlusionLut, coord).r, 0u);
  if(words==2)
    bits.y = imageLoad(occlusionLut, coord+ivec2(0,occlusionSize.y)).r;
  const vec3  viewDir        = normalize(ray);
  const float segDistM       = min(distZ, dist);
  const float cloudIgn       = interleavedGradientNoise();
  // The two words split a cumulative integral. With uniform visibility
  // and no per-run cloud modulation the midpoint cancels exactly.
  if(words==2) {
    bool dark = (bits.x|bits.y)==0u;
    bool lit  = (bits.x&bits.y)==0xffffffffu;
    if(dark || (lit && (scene.cloudParams.w<0.5 || scene.sunDir.y<=0.01 || segDistM<=40.0))) {
      float d = distZ/dist;
      vec3 tex = vec3(uv,fogCoord(d,128));
      float fade = fogFade(d,128);
      vec4 ms = textureLod(fogLutMs,tex,0);
      vec3 light = ms.rgb;
      if(lit)
        light += textureLod(fogLut,tex,0).rgb;
#if defined(FOG_SKY_VIS)
      else
        light *= scene.fogSkyVis;
#endif
      return vec4(light*fade,mix(1.0,ms.a,fade));
      }
    }
  [[dont_unroll]]
  for(int i=0; i<steps; i++) {
    const int runStart = i;
    const uint occlusion = bits[i/32];
    bool  bit    = bitfieldExtract(occlusion,i%32,1)!=0;
    float shadow = bit ? 1.0 : 0.0;

    {
      // scan for consecutive range of same bits
      uint oc = occlusion;
      if(bit)
        oc = oc ^ 0xFFFFFFFF;
      oc = oc & (0xFFFFFFFFu << (i%32));
      int lsb = findLSB(oc);
      i = (i/32)*32 + ((lsb<0) ? 31 : lsb-1);
    }

    const float t   = (i+(words==2 ? 1.0 : 0.5))/float(steps);
    const float dd  = (t*distZ)/(dist);

    const vec4  val = textureLod(fogLut, vec3(uv,fogCoord(dd, textureSize(fogLut,0).z)), 0) * fogFade(dd, textureSize(fogLut,0).z);
    if(bit) {
      const float d0M = (float(runStart) / float(steps)) * segDistM;
      const float d1M = (float(i + 1)    / float(steps)) * segDistM;
      shadow *= evalCloudShaftFactor(viewDir, d0M, d1M, cloudIgn);
      }
    scatteredLight += (val.rgb-prevVal.rgb)*shadow;
    prevVal = val;
#if defined(FOG_SKY_VIS)
    // in the sun's shadow the air is taken as closed to the sky too (Д1); how far that holds, the sky over the camera
    // says (below). The run's multiple scattering is the LUT's at its end minus at its start, faded in as `val`
    if(skyVisOn && !bit) {
      // the run's start is the end of the run before: read again only when that one was not read
      const vec3 msStart = (prevDd==msAtDd) ? msAt : textureLod(fogLutMs, vec3(uv,fogCoord(prevDd, textureSize(fogLutMs,0).z)), 0).rgb * fogFade(prevDd, textureSize(fogLut,0).z);
      const vec3 msEnd   = textureLod(fogLutMs, vec3(uv,fogCoord(dd, textureSize(fogLutMs,0).z)), 0).rgb * fogFade(dd, textureSize(fogLut,0).z);
      msDark += msEnd - msStart;
      msAtDd  = dd;
      msAt    = msEnd;
      }
    prevDd = dd;
#endif
    }
  // A slice of the LUT holds the light scattered up to its far end: the first one, read at any depth nearer than
  // its middle, puts the scattering of the whole slice (some 780 m of air at 50x) on a pixel a metre away, a veil of
  // 0.002 over every daytime pixel (step-2-shade.md, «Привыкание глаза: сделано»). The multiple scattering and the
  // transmittance fade in from the camera as the single scattering above does.
  const float d             = (distZ)/(dist);
  const float near          = fogFade(d, textureSize(fogLutMs,0).z);
  const vec4  ms            = textureLod(fogLutMs, vec3(uv,fogCoord(d, textureSize(fogLutMs,0).z)), 0);
  const float transmittance = mix(1.0, ms.a, near);
#if defined(FOG_SKY_VIS)
  // Д4 (step-2-shade.md, «Дымка в тени»): each step's multiple scattering by mix(its sun bit, 1, the sky over the
  // camera): under the crowns and in a cave the air in the sun's shadow is closed to the sky as well, in the open it
  // is not; 1 gives the fog as it is without this. Written through the shadowed part: ms*vis + lit*(1-vis), lit = ms - dark
  const float vis = scene.fogSkyVis;
  return vec4(scatteredLight + ms.rgb*near - msDark*(1.0-vis), transmittance);
#else
  return vec4(scatteredLight+ms.rgb*near, transmittance);
#endif
#endif
  }
#else
vec4 fog(vec2 uv, float z) {
  float dZ   = linearDepth(      z, scene.clipInfo);
  float d0   = linearDepth(dFogMin, scene.clipInfo);
  float d1   = linearDepth(dFogMax, scene.clipInfo);
  float d    = (dZ-d0)/(d1-d0);
  // return vec4(debugColors[min(int(d*textureSize(fogLut,0).z), textureSize(fogLut,0).z-1)%MAX_DEBUG_COLORS], 0);

  // fades in from the camera over half the first slice, as the volumetric fog
  const float near    = fogFade(d, textureSize(fogLut,0).z);
  const vec4  val     = textureLod(fogLut, vec3(uv,fogCoord(d, textureSize(fogLut,0).z)), 0);
  const vec3  viewDir = normalize(inverse(vec3(inPos, 1.0)));
  const float cShaft  = evalCloudShaftFactor(viewDir, 0.0, max(dZ - d0, 0.0) * 0.01, interleavedGradientNoise());
  return vec4(val.rgb * near * cShaft, mix(1.0, val.a, near));
  }
#endif

#if !defined(GL_COMPUTE_SHADER)
float sampleCloudSkyTrans(vec2 uv) {
  const ivec2 sz   = textureSize(cloudTex, 0);
  const vec2  fpos = uv * vec2(sz) - 0.5;
  const ivec2 p0   = ivec2(floor(fpos));
  const vec2  fr   = clamp(fpos - vec2(p0), vec2(0.0), vec2(1.0));
  const ivec2 maxC = sz - ivec2(1);

  const float a00 = texelFetch(cloudTex, clamp(p0 + ivec2(0, 0), ivec2(0), maxC), 0).a;
  const float a10 = texelFetch(cloudTex, clamp(p0 + ivec2(1, 0), ivec2(0), maxC), 0).a;
  const float a01 = texelFetch(cloudTex, clamp(p0 + ivec2(0, 1), ivec2(0), maxC), 0).a;
  const float a11 = texelFetch(cloudTex, clamp(p0 + ivec2(1, 1), ivec2(0), maxC), 0).a;

  const float w00 = (a00 >= 0.0) ? (1.0 - fr.x) * (1.0 - fr.y) : 0.0;
  const float w10 = (a10 >= 0.0) ? (      fr.x) * (1.0 - fr.y) : 0.0;
  const float w01 = (a01 >= 0.0) ? (1.0 - fr.x) * (      fr.y) : 0.0;
  const float w11 = (a11 >= 0.0) ? (      fr.x) * (      fr.y) : 0.0;
  const float ws  = w00 + w10 + w01 + w11;
  if(ws <= 1e-5)
    return 1.0;
  return clamp((a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11) / ws, 0.0, 1.0);
  }

void main_frag() {
  const ivec2 size = textureSize(depth,0);
  inPos = vec2(gl_FragCoord.xy)/vec2(size);
  inPos = inPos*2.0 - vec2(1.0);

  vec2 uv     = vec2(gl_FragCoord.xy)/vec2(size);
  vec3 view   = normalize(inverse(vec3(inPos,1.0)));
  vec3 sunDir = scene.sunDir;

  const float dMax   = texelFetch(depth,ivec2(gl_FragCoord.xy),0).r;
  const bool  isSky  = (dMax==1.0);

  //const vec3  maxVal = isSky ? textureLod(fogLut, vec3(uv, textureSize(fogLut,0).z-1), 0).rgb : vec3(0);
  const vec4  val    = fog(uv,textureSize(fogLut,0).z==128 ? min(dMax,dFogMax) : dMax);

  vec3  lum = val.rgb;// - maxVal;
  float tr  = isSky ? 1 : val.a;
  if(isSky && scene.cloudParams.w > 0.5) {
    // Match sky.frag: background sky had maxFog*cld.a subtracted; opaque clouds keep their physical radiance.
    lum *= sampleCloudSkyTrans(uv);
    }

  lum *= scene.GSunIntensity;
  if(textureSize(fogLut,0).z==128 && scene.isNight>0.0) {
    // Stars, clouds and the moon are behind the local bank. Scattered moonlight is in front.
    if(isSky)
      tr = mix(1.0,val.a,scene.isNight);
    lum += moonMist(uv,scene.viewProjectLwcInv,scene.isNight,scene.fogSkyVis,scene.cloudParams.z*scene.cloudParams.w,val.a);
    }
  lum *= scene.exposure;

  outColor = vec4(lum, 1.0-tr);
  }
#else
void main_comp() {
  const ivec2 size = imageSize(occlusionLut).xy/ivec2(1,mask.words);
  if(invocationID.x>=size.x || invocationID.y>=size.y)
    return;

  // trace from the top-left depth pixel of the texel's block: the block centre lies on a pixel border
  const ivec2 depthSize = textureSize(depth,0);
  const ivec2 depthPix  = min(ivec2(invocationID.xy)*((depthSize + size - 1)/size), depthSize-1);
  inPos = vec2(depthPix+vec2(0.5))/vec2(depthSize);
  inPos = inPos*2.0 - vec2(1.0);

  vec2  uv     = inPos*vec2(0.5)+vec2(0.5);
  vec3  view   = normalize(inverse(vec3(inPos,1.0)));
  vec3  sunDir = scene.sunDir;
  float z      = min(texelFetch(depth,depthPix,0).r, dFogMax);

  fog(uv,z);
  }
#endif

void main() {
#if defined(GL_COMPUTE_SHADER)
  main_comp();
#else
  main_frag();
#endif
  }
