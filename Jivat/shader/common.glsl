#ifndef COMMON_GLSL
#define COMMON_GLSL

#extension GL_EXT_samplerless_texture_functions : enable

const float M_PI = 3.1415926535897932384626433832795;

//Environment
const float RPlanet  = 6360e3;       // Radius of the planet in meters
const float RClouds  = RPlanet+3000; // Clouds height in meters
const float RAtmos   = 6460e3;       // Radius of the atmosphere in meters

const float Ffresnel = 0.02;
const float IorWater = 1.0 / 1.333; // air / water (1.52 was glass)
const float IorAir   = 1.333;      // water / air
const vec3  WaterAlbedo = vec3(0.8,0.9,1.0);
// Soft particles (cm): the fade before the scene behind a sprite, and the fade next to the camera [from, to].
// Particle emission as a share of the sun's intensity: about 1/(exposure*GSunIntensity) at noon, where the
// exposure is 1/(2.5*1.25*the luminance of lit white) (sky_exposure.comp).
const float EmissiveSunRatio  = 1.7;
const float EmissiveMaxGain   = 6.0;   // about 2.6 EV over the noon look
// A glowing mesh (materials.json "emissive"): the colour of its heat (emberColour) times up to this before that gain.
// Its share rides in the G-buffer ORM alpha below the own-material bit: alpha 1 - EmissiveOrmCode*share keeps the
// "own" test (> 0.5).
const float EmissiveMeshPeak  = 0.6;
const float EmissiveOrmCode   = 0.49;
// Glowing charcoal by its share of heat: dull red where a block glows through (about 700 C) to orange deep in a crack
// (about 1000 C). Albedo as the colour went white at a peak of 4 (r3) and read as lamp-lit orange paint below it (r5).
// A window lit of an evening (materials/window_glow.glsl): bit 7 of the hint bits (without bit 6) next to the
// glow's share in the ORM alpha. Its light is a candle's off the walls of the room behind, not the heat of embers;
// the albedo stays.
// Leaves (reports/engine/2026-11-14-living-foliage): bit 6 of the hint bits. Such a pixel keeps in gbufOrm.b, in
// place of metal (a leaf has none), the share of the sun it lets through; r, g and a = 1 as any own material. The
// sun reads it (direct_light.frag, lighting/foliage_light.glsl); every other reader of metal takes gbufOrmMaterial.
// Grass blades (reports/engine/2026-11-14-grass-system, issue #1362): bits 6 and 7 together (window and foliage are
// mutually exclusive in materials.json and DrawBuckets). Separates blades (grass.frag) from opaque `foliage`
// materials and from far meadow ground (grass_ground.glsl, which carries GBufFoliageBit alone for translucency).
const int   GBufFoliageBit = 1 << 6;
const int   GBufWindowBit  = 1 << 7;
const int   GBufGrassBits  = GBufFoliageBit | GBufWindowBit;
const int   GBufCrownBit   = 1 << 0;
// Cloth with Charlie fabric sheen (materials.json "sheen"): bits 0 and 7 without bit 6 (crowns never carry window
// glow, so 0x81 is disjoint from crowns, windows, foliage and grass). Encodes sheen strength [0..1] in gbufOrm.a.
const int   GBufClothMask  = GBufCrownBit | GBufFoliageBit | GBufWindowBit;
const int   GBufClothBits  = GBufCrownBit | GBufWindowBit;
const vec3  WindowColour   = vec3(1.0, 0.45, 0.10);
const float WindowMeshPeak = 0.17;

bool isGBufWindow(float v) {
  int x = int(v*255.0 + 0.5);
  return (x & GBufClothMask)==GBufWindowBit;
  }

bool isGBufFoliage(float v) {
  int x = int(v*255.0 + 0.5);
  return (x & GBufFoliageBit)!=0;
  }

bool isGBufGrass(float v) {
  int x = int(v*255.0 + 0.5);
  return (x & GBufGrassBits)==GBufGrassBits;
  }

// A tree's crown (lighting/crown_light.glsl): bit 0 of the hint bits (excluding cloth bit-combo 0x81). Such a pixel
// keeps the shade of the crown at its depth in the ORM alpha, in the code of a glow's share (1 at the outside: the
// alpha of any own material) - a crown does not glow. Every light pass multiplies its light by it; with the foliage
// bit the sky and the lamps come through the leaf as the sun does
bool isGBufCrown(float v) {
  int x = int(v*255+0.5);
  return (x & GBufCrownBit)!=0 && (x & GBufGrassBits)!=GBufWindowBit;
  }

bool isGBufCloth(float v) {
  int x = int(v*255.0 + 0.5);
  return (x & GBufClothMask)==GBufClothBits;
  }

float clothEncodeSheen(float sheen) {
  return mix(0.55, 0.99, clamp(sheen, 0.0, 1.0));
  }

float clothDecodeSheen(float ormA) {
  if(ormA>=0.995)
    return 0.5;
  return clamp((ormA - 0.55)/(0.99 - 0.55), 0.0, 1.0);
  }

// rays: the rays of the probes meet this crown at the density of its needles (BK2_CROWN_RAYS). The lowest of the eight
// bits keeps it: an even code
float gbufCrownShadeCode(float shade, bool rays) {
  const int code = int((1.0 - EmissiveOrmCode*(1.0 - shade))*255.0 + 0.5);
  return float(rays ? (code & ~1) : (code | 1))/255.0;
  }

// what the crown leaves of the light of the pixel; 1 for any other pixel. orm: the raw G-buffer ORM
float gbufCrownShade(vec4 orm, float hint) {
  if(orm.a<=0.5 || !isGBufCrown(hint))
    return 1.0;
  if(orm.a>253.5/255.0)
    return 1.0; // the outside in either code
  return clamp(1.0 - (1.0 - orm.a)/EmissiveOrmCode, 0.0, 1.0);
  }

// the same for the light of the probes: rays that met the crown have already taken its shade
float gbufCrownShadeProbes(vec4 orm, float hint) {
  return (int(orm.a*255.0 + 0.5) & 1)==0 ? 1.0 : gbufCrownShade(orm, hint);
  }

vec3 emberColour(float share) {
  return mix(vec3(0.5, 0.04, 0.004), vec3(1.0, 0.3, 0.04), share);
  }
// The glow of an own mesh by the raw G-buffer ORM of its pixel (main.frag mainGBuffer): its own luminance under the
// exposure, as a flame's. Every pass of the ambient light adds it after the exposure - ambient_light.frag and the
// probes' probe_ambient.frag; a pass without it leaves the embers as dark as their albedo
bool isGBufHair(float v);

vec3 emissiveMeshGlow(vec4 orm, float hint, float sunIntensity, float exposure) {
  if(orm.a<=0.5 || orm.a>=0.999 || isGBufCrown(hint) || isGBufHair(hint) || isGBufCloth(hint))
    return vec3(0);
  const float share = (1.0 - orm.a)/EmissiveOrmCode;
  const float gain  = min(EmissiveSunRatio * sunIntensity * exposure, EmissiveMaxGain);
  if(isGBufWindow(hint))
    return WindowColour * (share*WindowMeshPeak) * gain;
  return emberColour(share) * (share*EmissiveMeshPeak) * gain;
  }
const float SoftParticleDepth = 15.0;
const vec2  SoftParticleNear  = vec2(30.0, 100.0);
const float WaterF0        = 0.0204; // ((1.333-1)/(1.333+1))^2
// Ripples finer than the wave normal, as a GGX roughness (alpha = r^2): the sea in a 5 m/s wind has a
// mean square slope of about 0.029 (Cox and Munk), alpha ~0.24; still water in a pot about 0.06.
const float WaterRoughness    = 0.45;
const float PotWaterRoughness = 0.25;

// in vanilla game night time attenuated as rgb{18 16 60}
const float GMoonIntensity = 0.36;
const vec3  NightAmbient   = vec3(0.3, 0.26, 1)*GMoonIntensity;

const vec3  GGroundAlbedo = vec3(0.3);
const float Fd_Lambert    = (1.0/M_PI);
const float Fd_LambertInv = (M_PI);

const vec3 debugColors[] = {
  vec3(1,1,1),
  vec3(1,0,0),
  vec3(0,1,0),
  vec3(0,0,1),
  vec3(1,1,0),
  vec3(1,0,1),
  vec3(0,1,1),
  vec3(1,0.5,0),
  vec3(0.5,1,0),
  vec3(0,0.5,1),
  };

// depth range of the fog LUT slices (fog_view_lut.comp)
const float dFogMin = 0;
const float dFogMax = 0.9999;

// The shared 128-layer volume stores integrals at quadratic slice ends.
// Legacy 32/64-layer LUTs keep their existing linear sampling convention.
float fogBoundary(float u, int layers) {
  return layers==128 ? u*u : u;
  }

float fogCoord(float d, int layers) {
  return layers==128 ? sqrt(clamp(d,0.0,1.0))-0.5/float(layers) : d;
  }

float fogFade(float d, int layers) {
  float scale = layers==128 ? float(layers*layers) : 2.0*float(layers);
  return clamp(d*scale,0.0,1.0);
  }

float linearDepth(float d, vec3 clipInfo) {
  // z_n * z_f,  z_n - z_f, z_f
  return (clipInfo[0] / (clipInfo[1] * d + clipInfo[2]));
  }

// Shlick's approximation of the Fresnel factor.
vec3 fresnelSchlick(vec3 F0, float cosTheta) {
  return F0 + (vec3(1.0) - F0) * pow(1.0 - cosTheta, 5.0);
  }

// https://www.scratchapixel.com/lessons/3d-basic-rendering/introduction-to-shading/reflection-refraction-fresnel
float fresnel(const vec3 incident, const vec3 normal, const float ior) {
  float cosi = clamp(-1, 1, dot(incident, normal));
  float etai = 1, etat = ior;
  if(cosi > 0) {
    float a = etai;
    etai = etat;
    etat = a;
    }
  // Compute sini using Snell's law
  float sint = etai / etat * sqrt(max(0.f, 1 - cosi * cosi));
  // Total internal reflection
  if(sint >= 1)
    return 1;

  float cost = sqrt(max(0.f, 1 - sint * sint));
  cosi = abs(cosi);
  float Rs = ((etat * cosi) - (etai * cost)) / ((etat * cosi) + (etai * cost));
  float Rp = ((etai * cosi) - (etat * cost)) / ((etai * cosi) + (etat * cost));
  float kr = (Rs * Rs + Rp * Rp) / 2;

  // As a consequence of the conservation of energy, transmittance is given by:
  // kt = 1 - kr;
  return kr;
  }

float safeacos(const float x) {
  return acos(clamp(x, -1.0, 1.0));
  }

// Sky LUT texels: a NaN/Inf (seen on lavapipe) would spread through exposure and irradiance to the
// whole frame. Bit test, since a compiler may fold isnan() away.
vec4 finiteOrZero(vec4 c) {
  for(int i=0; i<4; ++i)
    if((floatBitsToUint(c[i]) & 0x7F800000u)==0x7F800000u)
      c[i] = 0.0;
  return c;
  }

vec3 srgbDecode(vec3 color){
  return pow(color,vec3(2.2));
  }

vec3 srgbEncode(vec3 color){
  return pow(color,vec3(1.0/2.2));
  }

vec4 mixClr(vec4 s, vec4 d) {
  float a  =  (1-s.a)*d.a + s.a;
  if(a<=0.0)
    return vec4(0);
  vec3  c  = ((1-s.a)*d.a*d.rgb+s.a*s.rgb)/a;
  return vec4(c,a);
  }

float interleavedGradientNoise(vec2 pixel) {
  return fract(52.9829189f * fract(0.06711056f*float(pixel.x) + 0.00583715f*float(pixel.y)));
  }

// Opaque instances 0, flat world 2, water 8, remaining world 10.
// Alpha testing and material tags are independent of this two-bit field.
int surfaceClass(float hint) {
  return int(hint*255.0+0.5) & 10;
  }

bool isWorldMesh(float hint) {
  return (surfaceClass(hint) & 2)!=0;
  }

void decodeBits(float v, out bool flt, out bool atst, out bool water) {
  int x = int(v*255+0.5);

  flt   = surfaceClass(v)==2;
  atst  = (x & (1 << 2))!=0;
  water = surfaceClass(v)==8;
  }

bool isGBufFlat(float v) {
  return surfaceClass(v)==2;
  }

bool isGBufWater(float v) {
  return surfaceClass(v)==8;
  }

// Hair cards (reports/content/2026-11-npc-hair): bit 4 of the hint bits (without bit 5). Such a pixel keeps the normal
// of the hair's surface in gbufNormal and, in gbufOrm, r the strand's shade, g its number, b the direction of the
// strand as an angle around that normal (hair has no metal), a = 1.
// Eyeballs (reports/content/2026-11-hero-head/eye-shader.md): bit 5 of the hint bits (without bit 4).
// Human skin (reports/render-features/2026-12-01-skin-sss/README.md): bits 4 and 5 together (hair and eyeball are
// mutually exclusive; works for both custom PBR skin and original Gothic HUM_HEAD_/HUM_BODY_NAKED materials).
const int GBufHairBit  = 1 << 4;
const int GBufEyeBit   = 1 << 5;
const int GBufSkinBits = GBufHairBit | GBufEyeBit;

bool isGBufHair(float v) {
  int x = int(v*255.0 + 0.5);
  return (x & GBufSkinBits)==GBufHairBit;
  }

bool isGBufEye(float v) {
  int x = int(v*255.0 + 0.5);
  return (x & GBufSkinBits)==GBufEyeBit;
  }

bool isGBufSkin(float v) {
  int x = int(v*255.0 + 0.5);
  return (x & GBufSkinBits)==GBufSkinBits;
  }

// gbufOrm as the material's AO, roughness and metal: a leaf has no metal (GBufFoliageBit above)
vec4 gbufOrmMaterial(vec4 orm, float hint) {
  if(orm.a>0.5 && isGBufFoliage(hint))
    orm.b = 0.0;
  return orm;
  }

// The lid's shade of an eyeball whose rig has none (no face rig, a head without eyes.lid_shade): the mean over the
// open part of the test heads' eyes (0.65..0.73), not 0 and not 1
const float EyeLidFar = 0.7;

// How much light a hair gets by the share that reaches it straight through the hair over it (gbufOrm.r of hair:
// baked per point of a strand by groom_export.py, a card's hair map). The rest is scattered on the way, and a part
// of it arrives still
float hairShade(float reach) {
  return 0.22 + 0.78*reach;
  }

// Dual-scattering chromatic self-shadowing (Zinke 2008 / Karis 2016):
// Light penetrating deep hair (low reach) bounces multiple times through keratin pigment. Dark hair (high melanin)
// attenuates strongly (deep ~ 0.22), keeping shadowed dark hair rich and warm; melanin-free silver/white hair
// (high linear albedo) scatters through the volume with much lower absorption (deep ~ 0.58) so it stays bright
// silvery-white instead of turning muddy slate-grey in shadow or sky ambient.
vec3 hairMultiScatterTint(vec3 linearAlbedo, float reach) {
  const float r        = clamp(reach, 0.0, 1.0);
  const float luma     = max(dot(linearAlbedo, vec3(0.2126, 0.7152, 0.0722)), 1e-3);
  const vec3  chroma   = clamp(linearAlbedo / luma, vec3(0.35), vec3(1.65));
  const float deepBase = mix(0.22, 0.58, smoothstep(0.18, 0.72, luma));
  const vec3  deep     = clamp(deepBase * mix(vec3(1.0), chroma, 0.70), vec3(0.12), vec3(0.68));
  return mix(deep, vec3(1.0), r);
  }

// Decodes per-pixel hair roughness from G-buffer ORM.a (reports/render-features/2026-12-01-hair-next-gen):
// legacy orm.a >= 0.995 (hair cards and GRM1) keeps the exact default 0.40; GRM2 encodes [0.20..0.72] into [0.55..0.99].
float hairDecodeRoughness(float ormA) {
  if(ormA>=0.995)
    return 0.40;
  return mix(0.20, 0.72, clamp((ormA - 0.55)/(0.99 - 0.55), 0.0, 1.0));
  }

// Smooth wet-film hint [0..1] derived from GRM2 hair roughness (dry >= 0.38 -> 0, wet 0.22 -> 1).
// Strictly 0 for legacy hair cards / GRM1 (orm.a == 1.0 -> 0.40) and all dry hair.
float hairWetHint(float roughness) {
  return clamp((0.38 - roughness)/(0.38 - 0.22), 0.0, 1.0);
  }

// Reoriented Normal Mapping (Barré-Brisebois & Hill 2012):
// rotates a micro-detail or wrinkle tangent-space normal onto the macro base normal without washing out relief.
vec3 blendNormalRnm(vec3 baseN, vec3 detailN) {
  const vec3 t = baseN + vec3(0.0, 0.0, 1.0);
  const vec3 u = detailN * vec3(-1.0, -1.0, 1.0);
  return normalize(t * dot(t, u) - u * t.z);
  }

float packHiZ(float z) {
  // return z;
  return (z-0.95)*20.0;
  }

// From https://gamedev.stackexchange.com/questions/96459/fast-ray-sphere-collision-code.
float rayIntersect(vec3 v, vec3 d, float R) {
  float b = dot(v, d);
  float c = dot(v, v) - R*R;
  if(c > 0.0f && b > 0.0)
    return -1.0;
  float discr = b*b - c;
  if(discr < 0.0)
    return -1.0;
  // Special case: inside sphere, use far discriminant
  if(discr > b*b)
    return (-b + sqrt(discr));
  return -b - sqrt(discr);
  }

/*
 * Final output basically looks up the value from the skyLUT, and then adds a sun on top,
 * does some tonemapping.
 */
vec3 textureSkyLUT(in sampler2D skyLUT, const vec3 viewPos, vec3 rayDir, vec3 sunDir) {
  //const vec3  viewPos = vec3(0.0, RPlanet + push.plPosY, 0.0);
  float height = viewPos.y;
  vec3  up     = vec3(0,1,0); //NOTE: this is not a space-sim game, so just Y-up

  float horizonAngle  = safeacos(sqrt(height*height - RPlanet*RPlanet) / height);
  float altitudeAngle = horizonAngle - acos(dot(rayDir, up)); // Between -PI/2 and PI/2
  float azimuthAngle; // Between 0 and 2*PI
  if(abs(altitudeAngle) > (0.5*M_PI - .0001)) {
    // Looking nearly straight up or down.
    azimuthAngle = 0.0;
    } else {
    vec3 right   = cross(sunDir, up);
    vec3 forward = cross(up, right);

    vec3 projectedDir = normalize(rayDir - up*(dot(rayDir, up)));
    float sinTheta = dot(projectedDir, right);
    float cosTheta = dot(projectedDir, forward);
    azimuthAngle = atan(sinTheta, cosTheta) + M_PI;
    }

  // Non-linear mapping of altitude angle. See Section 5.3 of the paper.
  float v  = 0.5 + 0.5*sign(altitudeAngle)*sqrt(abs(altitudeAngle)*2.0/M_PI);
  vec2  uv = vec2(azimuthAngle / (2.0*M_PI), v);
  return textureLod(skyLUT, uv, 0).rgb;
  }

// Sample i-th point from Hammersley point set of NumSamples points total.
// See: http://holger.dammertz.org/stuff/notes_HammersleyOnHemisphere.html
vec2 sampleHammersley(uint i, uint numSamples) {
  uint  bits = bitfieldReverse(i);
  float vdc  = float(bits) * 2.3283064365386963e-10; // / 0x100000000
  return vec2(float(i)/float(numSamples), vdc);
  }

// Uniform sampling
vec3 sampleHemisphere(uint i, uint numSamples, float offsetAng) {
  const vec2  xi  = sampleHammersley(i,numSamples);
  const float u   = 1-xi.x;
  const float u1p = sqrt(1.0 - u*u);
  const float a   = M_PI*2.0*xi.y + offsetAng;
  return vec3(cos(a) * u1p, xi.x, sin(a) * u1p);
  }

// Cosine sampling
vec3 sampleHemisphereCos(uint i, uint numSamples, float offsetAng) {
  const vec2  xi  = sampleHammersley(i,numSamples);
  const float u   = sqrt(1 - xi.x);
  const float u1p = sqrt(1 - u*u);
  const float a   = M_PI*2.0*xi.y + offsetAng;
  return vec3(cos(a) * u1p, sin(a) * u1p, xi.x);
  }

vec3 sampleSphere(uint i, uint numSamples, float offsetAng) {
  // fibonacci_lattice
  const float PHI = 0.5*(sqrt(5.0) + 1.0);
  vec2 xy = vec2((float(i)+0.5)/float(numSamples), mod(float(i)/PHI, 1.0));

  vec2 pt = vec2(2.0*M_PI*xy.y, acos(2.0*xy.x - 1.) - M_PI*0.5);
  return vec3(cos(pt.x)*cos(pt.y), sin(pt.x)*cos(pt.y), sin(pt.y));
  }

vec3 projectiveUnproject(in mat4 projectiveInv, in vec3 pos) {
  vec4 o;
  o.x = pos.x * projectiveInv[0][0];
  o.y = pos.y * projectiveInv[1][1];
  o.z = pos.z * projectiveInv[2][2] + projectiveInv[3][2];
  o.w = pos.z * projectiveInv[2][3] + projectiveInv[3][3];
  return o.xyz/o.w;
  }

vec3 projectiveProject(in mat4 projective, in vec3 pos) {
  vec4 o;
  o.x = pos.x * projective[0][0];
  o.y = pos.y * projective[1][1];
  o.z = pos.z * projective[2][2] + projective[3][2];
  o.w = pos.z * projective[2][3] + projective[3][3];
  return o.xyz/o.w;
  }

vec2 msign( vec2 v ) {
  return vec2( (v.x>=0.0) ? 1.0 : -1.0,
               (v.y>=0.0) ? 1.0 : -1.0 );
  }

// https://www.shadertoy.com/view/llfcRl
uint octahedral_32( in vec3 nor ) {
  nor.xy /= (abs(nor.x) + abs(nor.y) + abs(nor.z));
  nor.xy  = (nor.z >= 0.0) ? (nor.xy) : (1.0-abs(nor.yx))*msign(nor.xy);
  return packSnorm2x16(nor.xy);
  }

vec3 i_octahedral_32( uint data ) {
  // Rune Stubbe's version
  vec2 v   = unpackSnorm2x16(data);
  vec3 nor = vec3(v, 1.0 - abs(v.x) - abs(v.y));
  float t = max(-nor.z, 0.0);
  nor.x += (nor.x>0.0) ? -t : t;
  nor.y += (nor.y>0.0) ? -t : t;
  return normalize(nor);
  }

uint floatToOrderedUint(float value) {
  uint uvalue = floatBitsToUint(value);
  uint mask = -int(uvalue >> 31) | 0x80000000;
  return uvalue ^ mask;
  }

uvec4 floatToOrderedUint(vec4 value) {
  uvec4 r;
  r.x = floatToOrderedUint(value.x);
  r.y = floatToOrderedUint(value.y);
  r.z = floatToOrderedUint(value.z);
  r.w = floatToOrderedUint(value.w);
  return r;
  }

float orderedUintToFloat(uint value) {
  uint mask = ((value >> 31) - 1) | 0x80000000;
  return uintBitsToFloat(value ^ mask);
  }

vec3 orderedUintToFloat(uvec3 value) {
  vec3 r;
  r.x = orderedUintToFloat(value.x);
  r.y = orderedUintToFloat(value.y);
  r.z = orderedUintToFloat(value.z);
  return r;
  }

vec4 orderedUintToFloat(uvec4 value) {
  vec4 r;
  r.x = orderedUintToFloat(value.x);
  r.y = orderedUintToFloat(value.y);
  r.z = orderedUintToFloat(value.z);
  r.w = orderedUintToFloat(value.w);
  return r;
  }

// the next packing/unpacking methods are taken from
// https://github.com/Microsoft/DirectX-Graphics-Samples/blob/master/MiniEngine/Core/Shaders/PixelPacking_R11G11B10.hlsli
uint packR11G11B10F(vec3 rgb) {
  rgb = min(rgb, uintBitsToFloat(0x477C0000));
  uint r = ((packHalf2x16(vec2(rgb.r, 0)) + 8) >> 4) & 0x000007FF;
  uint g = ((packHalf2x16(vec2(rgb.g, 0)) + 8) << 7) & 0x003FF800;
  uint b = ((packHalf2x16(vec2(rgb.b, 0)) + 16) << 17) & 0xFFC00000;
  return r | g | b;
  }

vec3 unpackR11G11B10F(uint rgb) {
  float r = unpackHalf2x16((rgb << 4)  & 0x7FF0).r;
  float g = unpackHalf2x16((rgb >> 7)  & 0x7FF0).r;
  float b = unpackHalf2x16((rgb >> 17) & 0x7FE0).r;
  return vec3(r, g, b);
  }

// This is like R11G11B10F except that it moves one bit from each exponent to each mantissa.
uint packR11G11B10E4F(vec3 rgb) {
  rgb = clamp(rgb, 0.0, uintBitsToFloat(0x3FFFFFFF));
  uint r = ((packHalf2x16(vec2(rgb.r, 0)) + 4) >> 3) & 0x000007FF;
  uint g = ((packHalf2x16(vec2(rgb.g, 0)) + 4) << 8) & 0x003FF800;
  uint b = ((packHalf2x16(vec2(rgb.b, 0)) + 8) << 18) & 0xFFC00000;
  return r | g | b;
  }

vec3 unpackR11G11B10E4F(uint rgb) {
  float r = unpackHalf2x16((rgb << 3)  & 0x3FF8).r;
  float g = unpackHalf2x16((rgb >> 8)  & 0x3FF8).r;
  float b = unpackHalf2x16((rgb >> 18) & 0x3FF0).r;
  return vec3(r, g, b);
  }

uint packUint2x16(uvec2 v){
  return (v.x & 0xFFFF) | ((v.y & 0xFFFF) << 16);
  }

uvec2 unpackUInt2x16(uint v) {
  //NOTE: correct spelling `unpackUint2x16` is reserved by extensions
  uvec2 ret;
  ret.x = v & 0xFFFF;
  ret.y = v >> 16;
  return ret;
  }

uint packUint4x8(uvec4 v){
  return (v.x & 0xFF) | ((v.y & 0xFF) << 8) | ((v.z & 0xFF) << 16) | ((v.w & 0xFF) << 24);
  }

uvec4 unpackUint4x8(uint v) {
  uvec4 r;
  r.x = (v      ) & 0xFF;
  r.y = (v >>  8) & 0xFF;
  r.z = (v >> 16) & 0xFF;
  r.w = (v >> 24) & 0xFF;
  return r;
  }

uint pack565_16(ivec3 a, uint b) {
  uint x = (a.x & 0x1F)   << 0;
  uint y = (a.y & 0x3F)   << 5;
  uint z = (a.z & 0x1F)   << 11;
  uint w = (  b & 0xFFFF);
  //uint d = uint(z*0xFFFF) << 16;
  return ((x | y | z) << 16) | w;
  }

uvec4 unpack565_16(uint p) {
  uvec4 ret;
  ret.w = p & 0xFFFF;
  p = p >> 16;
  ret.x = (p >>  0) & 0x1F;
  ret.y = (p >>  5) & 0x3F;
  ret.z = (p >> 11) & 0x1F;
  return ret;
  }

uint encodeNormal(vec3 n) {
  return octahedral_32(n);
  }

vec3 decodeNormal(uint n) {
  return i_octahedral_32(n);
  }

vec3 normalFetch(in usampler2D gbufNormal, ivec2 p) {
  const uint n = texelFetch(gbufNormal, p, 0).r;
  return decodeNormal(n);
  }

vec3 normalFetch(in utexture2D gbufNormal, ivec2 p) {
  const uint n = texelFetch(gbufNormal, p, 0).r;
  return decodeNormal(n);
  }

// A frame around a normal that the G-buffer and the light passes build alike (Duff et al. 2017, branchless): the
// angle of a hair strand is counted in it. It flips where n.z changes sign, so the writer takes the normal as the
// reader will decode it, not the one it encoded
void hairFrame(vec3 n, out vec3 t, out vec3 b) {
  const float sg = n.z>=0.0 ? 1.0 : -1.0;
  const float a  = -1.0/(sg + n.z);
  const float c  = n.x*n.y*a;
  t = vec3(1.0 + sg*n.x*n.x*a, sg*c, -sg*n.x);
  b = vec3(c, sg + n.y*n.y*a, -n.y);
  }

float encodeHairAngle(vec3 n, vec3 dir) {
  vec3 t, b;
  hairFrame(n, t, b);
  return atan(dot(dir,b), dot(dir,t))*(0.5/M_PI) + 0.5;
  }

// the strand's direction, root to tip, in the plane of the hair's surface
vec3 decodeHairDir(vec3 n, float angle) {
  vec3 t, b;
  hairFrame(n, t, b);
  const float a = (angle - 0.5)*(2.0*M_PI);
  return t*cos(a) + b*sin(a);
  }

uint wangHash(inout uint seed) {
  seed = uint(seed ^ uint(61)) ^ uint(seed >> uint(16));
  seed *= uint(9);
  seed = seed ^ (seed >> 4);
  seed *= uint(0x27d4eb2d);
  seed = seed ^ (seed >> 15);
  return seed;
  }

uint pcgHash(uint v) {
  uint state = v * 747796405u + 2891336453u;
  uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
  return (word >> 22u) ^ word;
  }

// PCG3D
// https://www.jcgt.org/published/0009/03/02/
// https://www.shadertoy.com/view/XlGcRh
// Produces three random unsigned integers using
// a seed of three unsigned integers
uvec3 pcg3d(uvec3 v) {
  v = v * 1664525u + 1013904223u;

  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;

  v ^= v >> 16u;

  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;

  return v;
  }

// fragCoords: 2D integer pixel position
// the bit depth of the R,G & B output channels
vec3 dither(vec2 fragCoords, uvec3 targetBits) {
  // NOTE: Separate noise per channel can have better visuals
  //       than single channel. When applied to multiple shaders, 
  //       same fragCoords result in same noise output. Possible
  //       to use PCG3D + coordinate offsets.

  // uvec3 irnd = pcg3d(uvec3(fragCoords.xyy));
  // vec3 nrnd;
  // nrnd.r = uintBitsToFloat((irnd.r & 0x007FFFFF) |  (0x3F800000));
  // nrnd.g = uintBitsToFloat((irnd.g & 0x007FFFFF) |  (0x3F800000));
  // nrnd.b = uintBitsToFloat((irnd.b & 0x007FFFFF) |  (0x3F800000));
  // nrnd = nrnd - 1;
  vec3 nrnd          = interleavedGradientNoise(fragCoords.xy).xxx;

  nrnd               = (nrnd * 2.0 - 1);
  vec3 divisionSteps = vec3(float((1 << targetBits.r) - 1),
                            float((1 << targetBits.g) - 1),
                            float((1 << targetBits.b) - 1));
  return  nrnd / divisionSteps;
  }

float drawInt(in vec2 where, in int n) {
  const float RESOLUTION = 0.5;
  int i=int((where*=RESOLUTION).y);
  if(0<i && i<6) {
    i = 6-i;
    for(int k=1, j=int(where.x); k-->0 || n>0; n/=10)
      if ((j+=4)<3 && j>=0) {
        int x = 0;
        if(i>4)
          x = 972980223;
        else if(i>3)
          x = 690407533;
        else if(i>2)
          x = 704642687;
        else if(i>1)
          x = 696556137;
        else
          x = 972881535;
        return float(x >> (29-j-(n%10)*3)&1);
        }
    }
  return 0;
  }

#endif
