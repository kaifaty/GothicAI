#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive    : enable

#include "scene.glsl"
#if defined(WATERFALL_VOLUME)
#include "water/water_boil.glsl"
layout(binding=17) uniform sampler2D waterMask;
#endif
#include "common.glsl"
#include "sky/night_fog.glsl"

#include "lighting/material_brdf.glsl"
#include "lighting/shadow_sampling.glsl"
#include "virtual_shadow/vsm_sun_shadow.glsl"

// Physically lit GPU-simulated waterfall particles:
//   kind 0 = velocity-stretched falling water streaks & torn whitewater plumes
//   kind 1 = sparkling ballistic splash droplets from rock/pool impacts
//   kind 2 = boiling 3D whitewater plunge cauldron
//   kind 3 = buoyant sunlit mist clouds (HG forward scattering + VSM shadows)
// Samples our 1024x1024 precomputed curl-fluid & lacy-foam textures (ZERO painted blue tint!).

layout(push_constant, std430) uniform FlipPush {
  uint  enabled;
  float mvScale;
  uint  cols;
  uint  rows;
  } flip;

layout(binding = 0, std140) uniform UboScene {
  SceneDesc scene;
  };
layout(binding = 2) uniform sampler2D  gbufferDepth;
layout(binding = 3) uniform sampler2D  textureSm0;
layout(binding = 4) uniform sampler2D  textureSm1;
layout(binding = 5) uniform utexture3D vsmPageTbl;
layout(binding = 6) uniform texture2D  vsmPageAtlas;
layout(binding = 7) uniform sampler3D  fogLut;
layout(binding = 8) uniform sampler3D  fogLutMs;
layout(binding = 9) uniform sampler2D  wfFluidTex;
layout(binding = 10) uniform sampler2D wfFoamTex;
layout(binding = 11) uniform sampler2D wfSurgePos;
layout(binding = 12) uniform sampler2D wfSurgeNeg;
layout(binding = 13) uniform sampler2D wfSurgeMv;
layout(binding = 14) uniform sampler2D wfBoilPos;
layout(binding = 15) uniform sampler2D wfBoilNeg;
layout(binding = 16) uniform sampler2D wfBoilMv;

layout(location = 0) in vec2  inUv;
layout(location = 1) in vec3  inWorldPos;
layout(location = 2) in vec4  inMeta;   // x: ageNorm, y: seed, z: baseAlpha, w: speedMps
layout(location = 3) in vec4  inBasis;  // xyz: +Y_local axis, w: waterY (cm)
layout(location = 4) in float inKind;
layout(location = 5) in vec3  inRight;  // +X_local axis (aligned with increasing cellU)

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

float wpSunShadow(vec3 pos) {
  if(scene.sunDir.y <= 0.01)
    return 0.0;
  if(textureSize(vsmPageTbl, 0).z == VSM_PAGE_MIPS) {
    const mat4 m   = scene.viewVirtualShadow;
    const vec4 sh0 = m * vec4(pos, 1.0);
    const vec4 sh1 = m * vec4(pos + vec3(32.0, 0.0, 0.0), 1.0);
    const vec4 sh2 = m * vec4(pos + vec3(0.0, 0.0, 32.0), 1.0);
    return vsmSunShadow(sh0.xyz / sh0.w, sh1.xy / sh1.w, sh2.xy / sh2.w, m, vec3(0.0, 1.0, 0.0),
                        0.32, scene.vsmPageOrigin, vsmPageTbl, vsmPageAtlas,
                        (scene.viewFlags2 & VF2_VSM_SUN_EARLY_OUT) != 0u);
    }
  return calcShadow(vec4(pos, 1.0), 0, scene, textureSm0, textureSm1);
  }

vec4 wpFog(float depth, vec2 uv) {
  if(scene.fogQuality == 0 || scene.underWater != 0)
    return vec4(0.0, 0.0, 0.0, 1.0);
  const float dZ = linearDepth(depth, scene.clipInfo);
  const float d0 = linearDepth(dFogMin, scene.clipInfo);
  const float d1 = linearDepth(dFogMax, scene.clipInfo);
  const float d  = clamp((dZ - d0) / max(d1 - d0, 1e-4), 0.0, 1.0);
  const float near = fogFade(d, textureSize(fogLut,0).z);
  vec4 val = textureLod(fogLut, vec3(uv,fogCoord(d, textureSize(fogLut,0).z)), 0);
  if(scene.fogQuality == 2) {
    const vec4 ms = textureLod(fogLutMs, vec3(uv,fogCoord(d, textureSize(fogLutMs,0).z)), 0);
    val = vec4(val.rgb + ms.rgb, ms.a);
    }
  float trans = mix(1.0,val.a,near);
  vec3 lum = val.rgb*near*scene.GSunIntensity;
  if(textureSize(fogLut,0).z==128)
    lum += moonMist(uv,scene.viewProjectLwcInv,scene.isNight,scene.fogSkyVis,scene.cloudParams.z*scene.cloudParams.w,trans);
  return vec4(lum*scene.exposure,trans);
  }

float henyeyGreenstein(float cosTheta, float g) {
  const float g2 = g * g;
  return (1.0 - g2) / (4.0 * M_PI * pow(max(1.0 + g2 - 2.0 * g * cosTheta, 1e-3), 1.5));
  }

vec2 fbCellUv(uint frameIdx, vec2 uv) {
  const uint cCnt = max(flip.cols, 1u);
  const uint rCnt = max(flip.rows, 1u);
  const uint idx  = frameIdx % (cCnt * rCnt);
  const uint col  = idx % cCnt;
  const uint row  = idx / cCnt;
  // Half-texel clamp inside a 256px cell prevents bilinear bleed from neighboring flipbook frames.
  const vec2 cu   = clamp(uv, vec2(0.5 / 256.0), vec2(255.5 / 256.0));
  return vec2((float(col) + cu.x) / float(cCnt),
              (float(row) + cu.y) / float(rCnt));
  }

float evalSixWay(vec3 dLocal, vec3 pos3, vec3 neg3) {
  const vec3 wp = max( dLocal, vec3(0.0));
  const vec3 wn = max(-dLocal, vec3(0.0));
  const float s = dot(wp + wn, vec3(1.0));
  return (dot(wp, pos3) + dot(wn, neg3)) / max(s, 1e-4);
  }

void sampleSixWayFlow(sampler2D tPos, sampler2D tNeg, sampler2D tMv,
                      vec2 cellUv, float frameF,
                      out vec4 outPos, out vec4 outNeg, out vec2 outNrm) {
  const uint  total   = max(flip.cols * flip.rows, 1u);
  const float wrapped = mod(frameF, float(total));
  const uint  f0      = uint(floor(wrapped)) % total;
  const uint  f1      = (f0 + 1u) % total;
  const float frac    = fract(wrapped);

  const vec4 mv0   = texture(tMv, fbCellUv(f0, cellUv));
  const vec4 mv1   = texture(tMv, fbCellUv(f1, cellUv));
  const vec2 flow0 = (mv0.rg * 2.0 - vec2(1.0)) * flip.mvScale;
  const vec2 flow1 = (mv1.rg * 2.0 - vec2(1.0)) * flip.mvScale;

  const vec2 uvA = fbCellUv(f0, cellUv - flow0 * frac);
  const vec2 uvB = fbCellUv(f1, cellUv + flow1 * (1.0 - frac));

  outPos = mix(texture(tPos, uvA), texture(tPos, uvB), frac);
  outNeg = mix(texture(tNeg, uvA), texture(tNeg, uvB), frac);
  outNrm = mix(mv0.ba, mv1.ba, frac) * 2.0 - vec2(1.0);
  }

// In stream mode the flipbook slot holds the same six sky samples as the
// opaque lighting pass. Foam scatters light from a broad range of directions.
vec3 streamSky(vec3 n) {
  ivec3 side = ivec3(greaterThanEqual(n, vec3(0.0)));
  vec3 weights = n*n;
  return texelFetch(wfSurgePos,ivec2(0,side.x),0).rgb*weights.x +
         texelFetch(wfSurgePos,ivec2(1,side.y),0).rgb*weights.y +
         texelFetch(wfSurgePos,ivec2(2,side.z),0).rgb*weights.z;
  }

// Additive optical depths commute. Neither target includes background light.
// Only the resolve pass samples the refracted scene.
void streamVolume(bool surface) {
  // Same full-resolution representative as the raster and resolve passes.
#if defined(WATERFALL_DETAIL)
  const int stride = 1;
#else
  int stride = surface ? 3 : int(flip.mvScale);
#endif
  ivec2 pixel = min(ivec2(gl_FragCoord.xy)*stride+((stride-1)/2),scene.screenRes-1);
  vec2 uv = (vec2(pixel)+.5)*scene.screenResInv;
  float z = texelFetch(gbufferDepth,pixel,0).r;
  vec4 bg = scene.viewProjectInv*vec4(uv*2.0-1.0,z,1.0);
  vec3 ray = bg.xyz-scene.camPos*bg.w;
  float limit = length(ray)/max(bg.w,1e-8);
  ray = normalize(ray);
  vec3 eye = scene.camPos-inWorldPos;
  float r = inMeta.w;
  float age = inMeta.x;
  float seed = inMeta.y;
  float strength = inMeta.z;
  vec3 n, pos;
  float tau, refractWeight = 0.0;
  float froth = 1.0;
  float detail = 1.0;
  float sheet = 0.0;
  bool impact = !surface && inKind>.5 && inUv.y>.5;
#if defined(WATERFALL_DETAIL)
  // The full-resolution draw contains only spherical drops and pool foam.
  const float aerosol=0.;
  const bool spray=true;
#else
  float aerosol = inKind>2.5 && !surface ? 1.0 : 0.0;
  bool spray=inKind>.5;
#endif
  if(surface) {
    // The closed ST-FLIP mesh contributes on both sides, including the
    // exit face when the camera is inside. Opaque geometry still occludes it.
    float distanceToEye = length(eye);
    if(distanceToEye>limit || strength<=0. || age<=-1.52 || inBasis.w<=-8.)
      discard;
    pos = inWorldPos;
    vec2 flow = vec2(inMeta.y,inUv.x);
    // Surface metadata carries transverse position and the 67-second
    // release phase. Foam travels with the gaps, fluid and film wrap at 64 s.
    vec4 fluid = textureLod(wfFluidTex,flow*vec2(1.,59./64.),0.);
    vec4 foam = textureLod(wfFoamTex,vec2(flow.x*2.1,inMeta.w*(129./67.))+fluid.ba*.018,0.);
    // Cycles uses a glass interface and a separate diffuse foam lobe.
    // The local whitewater grid follows the mesh, while fine ripples travel
    // with the release phase.
    vec4 film = textureLod(wfFluidTex,flow*vec2(.56,69./64.)+fluid.ba*.012,0.);
    float ridge = smoothstep(.36,.69,film.r+.14*(fluid.g-.4));
    float gain = max(.035,.65+4.*(.55*fluid.r+.45*foam.g-.46));
    float bubbles = min(.86,.54*inUv.y*gain*(.3+.95*ridge));
    // Negative time is the approach to the free fall. Cross-fade from
    // river shading as the two surfaces separate. Carry broken foam over
    // the lip until the resolved bubble field takes over.
    float crest = 1.-smoothstep(-.32,0.,age);
    float lace = smoothstep(.32,.77,.58*foam.r+.42*fluid.g);
    // The lip is oblique to the flow. Cover the outer lanes before they
    // leave the bed and break up the contact line with advected foam.
    float clearance = smoothstep(0.,mix(38.,16.,lace),limit-distanceToEye);
    strength *= smoothstep(-1.52,-1.02,age)*mix(1.,clearance,crest);
    float inlet = crest*smoothstep(-1.4,-.78,age);
    bubbles = mix(bubbles,max(bubbles,.16+.44*lace),inlet);
    // The closed bottom of the mesh sits below the receiving pool. Fade
    // into the existing impact foam before its end cap becomes visible.
    strength *= smoothstep(0.,48.,inBasis.w+16.*(lace-.5));
    if(strength<=0.)
      discard;
    // A grazing ray travels through the whole bend above the river bed.
    strength *= 1.+inlet*mix(1.8,.48,smoothstep(.15,.65,abs(ray.y)));
    vec3 ripple = vec3(fluid.b-.5,.24*(foam.a-.5),fluid.a-.5);
    n = normalize(inBasis.xyz+.32*ripple-ray*.001);
    if(dot(n,ray)>0.)
      n = -n;
    float facing = abs(dot(n,ray));
    float chord = 1./max(.47,facing);
    float scatter = .88*bubbles+.14*inUv.y*inUv.y;
    float extinction = .19+scatter;
    froth = scatter/extinction;
    // The ridges catch broad highlights while clear troughs transmit.
    sheet = (1.-bubbles)*(.15+.85*ridge)*(1.-.86*smoothstep(.32,1.6,age));
    strength *= smoothstep(0.,60.,distanceToEye);
    tau = strength*chord*extinction;
    detail = .45+1.45*ridge+.24*foam.g;
    // A ray has already crossed the river interface at the overlap.
    refractWeight = strength*(1.-bubbles)*mix(1.,.35,crest);
    } else if(inKind>1.5 && inKind<2.5) {
    // The wake lies on the displaced bowl. Sample in world space to avoid
    // a separate opaque white disc at every impact.
    vec3 delta = eye+ray*limit;
    pos = inWorldPos+delta;
    vec4 foam;
    if(impact) {
#if defined(WATERFALL_VOLUME)
      vec3 wake;
      vec2 flow;
      float weight;
      if(!isGBufWater(texelFetch(waterMask,pixel,0).a) ||
         !plungeSample(pos,int(inUv.y+.5)-1,wake,flow,weight) || wake.y<=.001)
        discard;
      // Two overlapping advection intervals. Both scales move with the
      // parcels, including the distortion of the fine bubble pattern.
      vec2 clock=vec2(float(scene.tickCount32%64000u)*.001)+vec2(0.,.5);
      vec2 phase=fract(clock)-.5;
      float blend=abs(phase.x)*2.;
      // Change the patch only while its weight is zero. Integer multiples
      // of 1/64 make the clock wrap continuous at both texture scales.
      const vec2 shift=vec2(13.,23.)/64.;
      vec2 uv0=(pos.xz*.01-flow*phase.x)*.46+fract(floor(clock.x)*shift);
      vec2 uv1=(pos.xz*.01-flow*phase.y)*.46+fract((floor(clock.y)+.5)*shift);
      vec4 a=textureLod(wfFoamTex,uv0,0.);
      vec4 b=textureLod(wfFoamTex,uv1,0.);
      foam=mix(a,b,blend);
      // The finest 34 cells span about 2.7 cm each at this scale.
      // Estimate a pixel footprint on the pool in cm. At grazing angles
      // retain the broader web instead of undersampling its thin walls.
      float footprint = 2.*limit*scene.screenResInv.y/
                        (abs(scene.project[1][1])*max(abs(ray.y),.08));
      float resolved = 1.-smoothstep(.45,1.35,footprint);
      float fine = foam.r;
      if(resolved>0.) {
        // Keep distortion within half a cell to avoid folding the web.
        float aFine = textureLod(wfFoamTex,uv0*2.35+(a.ba-.5)*.018,0.).r;
        float bFine = textureLod(wfFoamTex,uv1*2.35+(b.ba-.5)*.018,0.).r;
        fine = mix(fine,mix(aFine,bFine,blend),resolved);
        }
      float cells=smoothstep(.22,.71,.6*fine+.4*foam.g);
      tau=weight*wake.y*(.095+cells);
      n=normalize(vec3(-wake.x,1.,-wake.z));
#else
      discard;
#endif
      } else {
      float q = length(delta.xz)/r;
      if(q>=1.0 || abs(delta.y)>85.0)
        discard;
      foam=textureLod(wfFoamTex,pos.xz*.004,0.);
      float wave = exp(-100.0*(q-.79)*(q-.79));
      float lace = smoothstep(.18,.72,foam.r);
      tau = strength*(.29*wave+foam.g*(1.0-q))*(.22+.78*lace)*smoothstep(0.0,.12,age);
      n = normalize(vec3(delta.x/r*wave,1.0,delta.z/r*wave));
      }
    detail = .7+.45*foam.g;
    } else {
    // Intersect the visible chord, including rays starting inside a packet.
    float speed = max(length(inBasis.xyz),.01);
    vec3 axis = inBasis.xyz/speed;
    float k = r/max(inBasis.w,1.0)-1.0;
    vec3 o = eye+axis*(dot(eye,axis)*k);
    vec3 v = ray+axis*(dot(ray,axis)*k);
    // The vertex stage folds the minor-axis scale into this vector.
    o += inRight*dot(eye,inRight);
    v += inRight*dot(ray,inRight);
    float vv = dot(v,v);
    float mid = -dot(o,v)/vv;
    vec3 closest = o+mid*v;
    float h = (r*r-dot(closest,closest))/vv;
    if(h<=0.0)
      discard;
    float enter = max(mid-sqrt(h),0.0);
    float exitT = min(mid+sqrt(h),limit);
    if(exitT<=enter)
      discard;
    float len = exitT-enter;
    float face = enter>0.0 ? enter : exitT;
    pos = scene.camPos+ray*face;
    vec3 local = (o+v*face)/r;
    float edge = clamp(h*vv/(r*r),0.0,1.0);
    // A discarded soft edge cannot contribute lighting or refraction.
    if(aerosol>0. && strength*edge*edge*(impact ? 1.74 : 1.22)<.001)
      discard;
    n = local+axis*(dot(local,axis)*k)+inRight*dot(local,inRight);
    if(spray) {
      if(aerosol>0.0) {
        if(impact) {
          // Sample in the expanding plume, not on a stationary world plane.
          vec2 puff = local.xz*.38+local.y*vec2(.13,.41)+seed;
          vec4 curl = textureLod(wfFluidTex,puff+age*.24,0.);
          // On the coarse grid, use broad eddies instead of undersampling
          // bubble walls. Keep both scales attached to the moving plume.
          vec4 foam = textureLod(wfFoamTex,puff*1.35+curl.ba*.038,0.);
          float cloud = smoothstep(.26,.72,.54*curl.g+.46*foam.g);
          tau = strength*edge*edge*(.14+1.6*cloud)*smoothstep(0.,r,len);
          detail = .72+.56*cloud;
          } else {
          float mist = textureLod(wfFluidTex,pos.xz*.002+pos.y*.001+seed,0.0).g;
          tau = strength*edge*edge*(.22+mist)*smoothstep(0.,min(115.,r),len);
          }
        } else {
        tau = strength*edge*(1.0-exp(-.065*len));
        // Break up a resolved spray parcel in its own moving coordinates.
        // Fade to the continuous lobe before the flecks become subpixel.
        if(stride==1) {
          float radiusPx = r*abs(scene.project[1][1])*.5*float(scene.screenRes.y)/max(face,1.);
          float resolved = smoothstep(3.,10.,radiusPx);
          vec2 st = local.xz+local.y*vec2(.67,-.49);
          float flecks = textureLod(wfFoamTex,st*.083+seed,0.).g;
          tau *= mix(1.,.52+1.12*flecks,resolved);
          }
        froth = impact ? .85 : .32;
        }
      } else {
      // A release phase shared by neighbouring parcels advects texture
      // downstream. The vertical period stretches as the water accelerates.
      float air = inUv.y;
      float footprint = 2.0*max(face,1.)*scene.screenResInv.y/abs(scene.project[1][1]);
      float fine = 1.0-smoothstep(.4,3.5,footprint);
      // Project onto the jet centre plane. Sampling the ellipsoid front
      // wraps a straight streak into an arc at every overlapping packet.
      vec3 centre = scene.camPos+ray*clamp(mid,enter,exitT);
      vec3 d = centre-inWorldPos;
      vec2 flow = vec2(dot(centre.xz,vec2(.0031,.0019)),inUv.x+dot(axis,d)/speed);
      vec4 fluid = textureLod(wfFluidTex,flow,0.);
      vec4 foam = textureLod(wfFoamTex,flow*vec2(2.1,2.)+fluid.ba*.13,0.);
      float mass = mix(.49,fluid.r,1.-smoothstep(2.,12.,footprint));
      float bubbles = mix(.4,foam.g,.35+.65*fine);
      float nearWater = 1.-smoothstep(0.,140.,enter);
      if(enter<140.) {
        // Resolve the near side and the interior separately. Each sample
        // follows the visible ray, even with the camera inside the water.
        float interior = 0.;
        for(int i=0;i<3;++i) {
          vec3 p = eye+ray*(enter+len*(float(i)+.5)/3.);
          vec2 st = vec2(dot((p+inWorldPos).xz,vec2(.014,-.009)),4.*(inUv.x+dot(axis,p)/speed));
          interior += textureLod(wfFoamTex,st,0.).g;
          }
        // The closest film has more contrast than the suspended bubbles.
        float film = textureLod(wfFoamTex,flow*vec2(7.1,8.)+fluid.ba*.09,0.).g;
        bubbles = mix(bubbles,.55*film+.15*interior,nearWater);
        }
      // Carry clear sheets and frothy seams in the same release coordinates.
      // An integral number of texture repeats keeps the clock wrap invisible.
      vec4 film = textureLod(wfFluidTex,flow*vec2(3.4,2.)+fluid.ba*.07,0.);
      float fold = mix(.5,film.g,.4+.6*fine);
      float coverage = edge*smoothstep(.04,.91,edge+.88*(mass-.5)+.57*(fold-.5));
      float white = smoothstep(.19,.94,air+.42*(bubbles-.42)+.47*(mass-.5)+.32*(fold-.5));
      float metres = .01*len*strength*coverage;
      float absorption = .08;
      float crest = 1.-smoothstep(.15,.72,age);
      // Keep a linear contribution from sparse bubbles. Squaring the
      // smoothstep alone made long chords of partly aerated water disappear.
      float scattering = white*(.48+4.05*white)*(.25+mass+bubbles);
      // Unbroken water reflects the sky before the aerated plume takes over.
      sheet = crest*(.35+.65*fold)*(1.-white);
      scattering += .34*sheet;
      tau = metres*(absorption+scattering);
      froth = scattering/(absorption+scattering);
      detail = (.28+1.02*mass+.80*bubbles)*mix(1.,.52+1.28*bubbles,nearWater);
      // Corrugations run along the jet. Preserve the surface normal across
      // the flow so neighbouring facets can catch different parts of the sky.
      vec3 ripple = vec3(film.b-.5,foam.a-.5,film.a-.5);
      n = .54*n+(ripple-.78*axis*dot(ripple,axis))*(.74+.48*fine)-ray*.17;
      refractWeight = metres*(1.-white)*2.6;
      }
    n = normalize(n-ray*.001);
    if(dot(n,ray)>0.)
      n = -n;
    }
  if(tau+refractWeight<.001)
    discard;

  float shadow = wpSunShadow(pos);
  float cosView = clamp(dot(-ray,n),0.,1.);
  float fresnel = WaterF0+(1.-WaterF0)*pow(1.-cosView,5.);
  float rough = surface ? mix(.095,.55,froth) : mix(.18,.82,froth);
  float phase = henyeyGreenstein(dot(ray,scene.sunDir),mix(.36,.65,aerosol));
  float wrap = .48+.52*max(dot(n,scene.sunDir),0.);
  float selfShade = mix(.60,1.,exp(-.42*tau*(1.-wrap)));
  vec3 moon = mix(vec3(dot(NightAmbient,vec3(.2126,.7152,.0722))),NightAmbient,.57);
  vec3 diffuse = scene.ambient+streamSky(n)*.8+(.75+.25*n.y)*moon*Fd_Lambert;
  vec3 direct = scene.sunColor*shadow;
  vec3 radiance;
  if(surface) {
    // Broad sky and bounced daylight reach the bubbles even in a fold.
    vec3 fill = texelFetch(wfSurgePos,ivec2(1,1),0).rgb;
    vec3 daylight = scene.sunColor*Fd_Lambert;
    vec3 light = diffuse+.55*fill+.20*daylight+direct*(Fd_Lambert*wrap*.62+phase*.22);
    vec3 albedo = mix(vec3(.05,.13,.16),vec3(.92,.98,1.),froth);
    radiance = light*albedo*(detail*selfShade);
    // Preserve the mirror direction on water. Irradiance alone blurs the
    // horizon into a constant grey veil. Below the horizon use ground light.
    vec3 reflected = reflect(ray,n);
    float openSky = smoothstep(-.06,.18,reflected.y);
    vec3 environment = .21*streamSky(reflected);
    if(openSky>0.) {
      vec3 sky = textureSkyLUT(wfSurgeNeg,vec3(0,RPlanet,0),reflected,scene.sunDir)*scene.GSunIntensity;
      environment = mix(environment,sky,openSky*(1.-rough*rough));
      }
    float glint = pow(max(dot(reflected,scene.sunDir),0.),mix(430.,42.,rough));
    // Unbroken sheets redirect sky light through both interfaces.
    float reflection = (fresnel+(1.-fresnel)*.66*sheet)*refractWeight;
    environment += openSky*sheet*(1.5*fill+1.1*daylight);
    tau += reflection;
    radiance = mix(radiance,environment+direct*glint*3.,reflection/tau);
    } else {
    vec3 incident = diffuse+direct*(Fd_Lambert*wrap+phase*(.42+aerosol));
    // The sky fill on the top of the spray should not bleach the underside.
    if(impact) {
      float underside = smoothstep(.0,.55,ray.y);
      incident += (1.-underside)*(.65*texelFetch(wfSurgePos,ivec2(1,1),0).rgb+.26*scene.sunColor*Fd_Lambert);
      incident *= mix(vec3(1.),vec3(.39,.57,.62),underside);
      }
    vec3 albedo = mix(vec3(.14,.29,.31),vec3(.92,.97,1.),froth);
    radiance = incident*albedo*(selfShade*detail);
    if(inKind<1.5 && (froth<.98 || refractWeight>.01)) {
      vec3 reflected = reflect(ray,n);
      float glint = pow(max(dot(reflected,scene.sunDir),0.),mix(170.,10.,rough));
      float reflection = (fresnel+.24*sheet)*min(tau*(1.-froth)+refractWeight,1.);
      tau += reflection;
      vec3 sky = streamSky(reflected);
      radiance = mix(radiance,sky+direct*glint*4.,reflection/tau);
      }
    }
  vec4 clip = scene.viewProject*vec4(pos,1.);
  vec4 fog = wpFog(clamp(clip.z/max(.001,clip.w),0.,1.),uv);
  radiance = radiance*scene.exposure*fog.a+fog.rgb;

  // At native resolution only foam and small drops arrive here. They
  // scatter without bending the background. Match the premultiplied
  // scene and temporal mask convention of waterfall_resolve.frag.
  if(stride==1) {
    float alpha = 1.-exp(-tau);
    outColor = vec4(radiance*alpha,alpha);
    outReactive = vec4(.84*alpha,0.,0.,alpha);
    return;
    }
  // Store depth in metres to keep half-float moments within range.
  vec2 offset = (scene.viewProject*vec4(n,0.)).xy*.012*(1.-.65*froth);
  if(surface) {
    // Project the change in ray slope through a short refracting layer.
    // The resolve pass rejects offsets crossing foreground geometry.
    vec3 transmitted = refract(ray,n,1./1.333);
    vec4 delta = scene.viewProject*vec4(transmitted-ray,0.);
    vec2 shift = delta.xy-(uv*2.-1.)*delta.w;
    offset = shift*min(.065,32./max(clip.w,1.))*(1.-.65*froth);
    }
  outColor = vec4(radiance*tau,tau);
  outReactive = vec4(offset,1.,max(clip.w,0.)*.01)*refractWeight;
  }

void main() {
#if defined(WATERFALL_SURFACE)
  streamVolume(true);
#elif defined(WATERFALL_VOLUME)
  streamVolume(false);
#else
  const int   kind    = int(inKind + 0.5);
  const float age     = inMeta.x;
  const float seed    = inMeta.y;
  const float baseOp  = inMeta.z;
  const float speedM  = inMeta.w;
  const float waterY  = inBasis.w;

  const vec2  centered = inUv * 2.0 - vec2(1.0);
  const float rad      = length(centered);
  if((flip.enabled == 0u || kind == 1) && rad >= 1.0)
    discard;

  // Soft depth fade against opaque rocks/cliffs/hero + camera near/far fade.
  const float ownZ    = linearDepth(gl_FragCoord.z, scene.clipInfo);
  const float bgZ     = linearDepth(texelFetch(gbufferDepth, ivec2(gl_FragCoord.xy), 0).r, scene.clipInfo);
  const float fadeCm  = (kind == 3) ? 165.0 : ((kind == 2) ? 95.0 : 42.0);
  const float touch   = smoothstep(0.0, fadeCm, max(bgZ - ownZ, 0.0));
  const float nearF   = smoothstep(32.0, 130.0, ownZ);
  const float camDist = length(inWorldPos - scene.camPos);
  const float farF    = 1.0 - smoothstep(9500.0, 13800.0, camDist);

  const vec3  toCam   = normalize(scene.camPos - inWorldPos);
  const vec3  view    = -toCam;
  const float sunSh   = wpSunShadow(inWorldPos);
  const float sunElev = smoothstep(-0.02, 0.22, scene.sunDir.y);
  const float cosT    = dot(view, scene.sunDir);
  const float phase   = mix(0.28, henyeyGreenstein(cosT, 0.62), 0.72);
  // Neutral natural ambient (NO artificial baby-blue tint — takes real color from sun/sky!).
  const vec3  nightAmb = scene.ambient * 0.80 + NightAmbient * 0.068;
  const vec3  dayAmb   = scene.ambient * 1.18 + NightAmbient * 0.06;
  const vec3  ambBase  = mix(nightAmb, dayAmb, sunElev);

  const vec2 seedOff = vec2(fract(seed * 0.371), fract(seed * 0.619));
  float alpha = 0.0;
  vec3  color = vec3(0.0);
  float react = 0.45;

  if(flip.enabled != 0u && kind != 1) {
    // 6-Way Blender Mantaflow FLIP Volumetric Shading + Cyclic DIS Optical Flow Frame Interpolation!
    // Kind 0 uses wfSurge (cropped smoothly into an organic teardrop billow); Kind 2 & 3 use wfBoil
    // zoomed onto the active churning whitewater mound (rows 0.30..0.86) with soft elliptical edge dissolve.
    const float vRaw    = 1.0 - inUv.y; // DDS row 0 is top (+up), row H-1 is bottom (-up)
    const vec2  cellUv  = (kind == 0)
        ? vec2(inUv.x, vRaw)
        : vec2(mix(0.08, 0.92, inUv.x), mix(0.30, 0.86, vRaw));
    const float totalF  = float(max(flip.cols * flip.rows, 1u));
    const float cycles  = (kind == 0) ? 1.15 : ((kind == 2) ? 1.05 : 0.70);
    const float frameF  = fract(seed * 0.379) * totalF + age * totalF * cycles;

    vec4 sPos, sNeg;
    vec2 nrmXY;
    if(kind == 0) {
      sampleSixWayFlow(wfSurgePos, wfSurgeNeg, wfSurgeMv, cellUv, frameF, sPos, sNeg, nrmXY);
      } else {
      sampleSixWayFlow(wfBoilPos, wfBoilNeg, wfBoilMv, cellUv, frameF, sPos, sNeg, nrmXY);
      }

    // Organic elliptical envelope guarantees ZERO rectangular card silhouettes while preserving full FLIP detail!
    const float rEllip  = length(vec2(centered.x * 1.12, centered.y * 1.06));
    const float softEnv = 1.0 - smoothstep(0.16, 0.96, rEllip + (1.0 - sPos.a) * 0.26);
    const float texAlpha = sPos.a * softEnv;
    if(texAlpha <= 0.012)
      discard;

    const float lifeEnv = (kind == 3)
        ? smoothstep(0.0, 0.24, age) * (1.0 - smoothstep(0.48, 1.0, age))
        : ((kind == 2)
            ? smoothstep(0.0, 0.14, age) * (1.0 - smoothstep(0.56, 1.0, age))
            : smoothstep(0.0, 0.12, age) * (1.0 - smoothstep(0.70, 1.0, age)));
    const float waterFade = (kind == 3)
        ? smoothstep(-14.0, 52.0, inWorldPos.y - waterY)
        : ((kind == 2)
            ? smoothstep(-22.0, 14.0, inWorldPos.y - waterY)
            : smoothstep(-10.0, 16.0, inWorldPos.y - waterY));

    const float aer = clamp(smoothstep(1.0, 8.5, speedM), 0.38, 1.0);
    if(kind == 0) {
      alpha = clamp(texAlpha * lifeEnv * baseOp * mix(0.68, 1.08, aer) * touch * waterFade * nearF * farF, 0.0, 0.68);
      react = 0.76;
      } else if(kind == 2) {
      alpha = clamp(texAlpha * lifeEnv * baseOp * 1.28 * touch * waterFade * nearF * farF, 0.0, 0.54);
      react = 0.66;
      } else {
      alpha = clamp(texAlpha * lifeEnv * baseOp * 1.05 * touch * waterFade * nearF * farF, 0.0, 0.085);
      react = 0.22;
      }
    if(alpha <= 0.003)
      discard;

    // Exact 6-Way directional volumetric lighting in quad's orthonormal basis (+Right, +Up, +ToCam).
    const vec3 R     = normalize(inRight);
    const vec3 U     = normalize(inBasis.xyz);
    const vec3 F     = toCam;
    const vec3 sunL  = vec3(dot(scene.sunDir, R), dot(scene.sunDir, U), dot(scene.sunDir, F));
    const vec3 skyL  = vec3(dot(vec3(0.0, 1.0, 0.0), R), dot(vec3(0.0, 1.0, 0.0), U), dot(vec3(0.0, 1.0, 0.0), F));

    const float sun6    = evalSixWay(sunL,  sPos.rgb, sNeg.rgb);
    const float skyUp6  = evalSixWay(skyL,  sPos.rgb, sNeg.rgb);
    const float lakeDn6 = evalSixWay(-skyL, sPos.rgb, sNeg.rgb);
    const float backSss = sNeg.b; // real Cycles transmitted light from behind the water volume

    const float softSh   = mix((kind == 3) ? 0.34 : 0.40, 1.0, sunSh);
    // Volumetric self-shadowing contrast: deep troughs stay weighty blue-grey, sunlit crests pop bright white!
    const float sunTerm  = sun6 * ((kind == 3) ? 0.88 : 1.40) + backSss * phase * ((kind == 3) ? 1.15 : 0.64);
    const vec3  sunLit   = scene.sunColor * sunTerm * softSh * sunElev * Fd_Lambert;
    const vec3  ambLit   = ambBase * (0.20 + 0.88 * skyUp6 + 0.32 * lakeDn6);

    // Sparkling GGX liquid highlights using Cycles baked view-space surface normals (mv.ba) & mask (neg.a).
    vec3 glint = vec3(0.0);
    if(kind != 3) {
      const float nz    = sqrt(max(1.0 - dot(nrmXY, nrmXY), 0.06));
      const vec3  pNorm = normalize(R * nrmXY.x + U * nrmXY.y + F * nz);
      const float rough = (kind == 2) ? 0.24 : mix(0.07, 0.26, aer * 0.6);
      const vec3  spec  = materialSpecular(pNorm, toCam, scene.sunDir, vec3(0.028), rough);
      const float gMul  = (kind == 2) ? 0.48 : 1.10;
      glint = spec * scene.sunColor * max(dot(pNorm, scene.sunDir), 0.0) * softSh * sunElev * sNeg.a * gMul;
      }

    // Subtle physical optical depth tint in self-shadowed bulk-water troughs, neutral crisp white on lit foam.
    const float litAmt = clamp(skyUp6 * 0.55 + sun6 * 0.45, 0.0, 1.0);
    const vec3  tint   = mix(vec3(0.80, 0.86, 0.92), vec3(0.99, 0.99, 1.00), litAmt);
    color = (tint * (sunLit + ambLit) + glint) * scene.exposure;
    } else if(kind == 1) {
    // Kind 1: Fine airy micro-droplet spray cloud + sparkling sunlit mist veil (NO chunky solid oval "rice grains"!).
    const float lifeEnv   = smoothstep(0.0, 0.14, age) * (1.0 - smoothstep(0.50, 1.0, age));
    const float waterFade = smoothstep(-8.0, 16.0, inWorldPos.y - waterY);

    // Rotate UV per-particle so neighboring spray puffs never align into repetitive patterns.
    const float ang  = seed * 1.37;
    const float ca   = cos(ang), sa = sin(ang);
    const vec2  rotC = vec2(centered.x * ca - centered.y * sa, centered.x * sa + centered.y * ca);
    const vec2  rUv  = rotC * 0.5 + vec2(0.5);

    // Multi-scale micro-droplet speckle breakup + soft surrounding spray veil.
    const vec4  fLo    = texture(wfFoamTex,  rUv * 1.55 + seedOff);
    const vec4  fHi    = texture(wfFoamTex,  rUv * 2.95 + seedOff * 1.73 + vec2(0.29, -age * 0.14));
    const float fFluid = texture(wfFluidTex, rUv * 0.85 + seedOff * 0.61 + vec2(0.0, -age * 0.18)).g;

    // Tiny glittering droplet specks (1-3 cm) embedded inside a very delicate translucent mist puff.
    const float specks    = smoothstep(0.42, 0.80, fHi.r * fLo.r * 1.85 + fLo.g * 0.20);
    const float sprayVeil = smoothstep(0.22, 0.78, fLo.g * 0.60 + fFluid * 0.40) * 0.22;
    const float softEnv   = pow(clamp(1.0 - smoothstep(0.04, 0.96, rad + (fLo.g - 0.5) * 0.28), 0.0, 1.0), 1.65);

    alpha = clamp((specks * 0.62 + sprayVeil) * softEnv * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.42);
    if(alpha <= 0.003)
      discard;

    const vec2  n2       = fHi.ba * 2.0 - vec2(1.0);
    const vec3  upAxis   = normalize(inBasis.xyz);
    const vec3  rightAxis = normalize(cross(toCam, upAxis));
    const vec3  pNorm    = normalize(toCam * 0.72 + rightAxis * (centered.x * 0.35 + n2.x * 0.45)
                                     + upAxis * (centered.y * 0.35 + n2.y * 0.45));
    const float softSh   = mix(0.36, 1.0, sunSh);
    const float ndl      = clamp((dot(pNorm, scene.sunDir) + 0.45) / 1.45, 0.0, 1.0);
    const vec3  sunLit   = scene.sunColor * (ndl * 0.78 + phase * 1.05) * softSh * sunElev * Fd_Lambert;
    const vec3  spec     = materialSpecular(pNorm, toCam, scene.sunDir, vec3(0.025), 0.10);
    const vec3  glint    = spec * scene.sunColor * max(dot(pNorm, scene.sunDir), 0.0) * softSh * sunElev * specks * 0.75;
    const float topGrad  = mix(0.82, 1.08, clamp(inUv.y, 0.0, 1.0));
    color = (vec3(0.92, 0.95, 0.98) * topGrad * (sunLit + ambBase * 1.05) + glint) * scene.exposure;
    react = 0.46;
    } else if(kind == 0) {
    // Kind 0 (procedural v3.1 fallback for falling water streaks/plumes).
    const float lifeEnv   = smoothstep(0.0, 0.12, age) * (1.0 - smoothstep(0.68, 1.0, age));
    const float waterFade = smoothstep(-10.0, 18.0, inWorldPos.y - waterY);

    // Sample high-res 1024^2 curl-advected fluid filament + micro-droplet texture!
    const vec2 fUv    = inUv * vec2(0.32, 0.42) + seedOff + vec2(0.0, -age * 0.22);
    const vec4 fSamp  = texture(wfFluidTex, fUv);
    const vec2 n2     = fSamp.ba * 2.0 - vec2(1.0);

    // Tapered droplet / liquid-streak silhouette (narrow sharp head & wispy tail).
    const float taperX = centered.x * mix(1.25, 0.88, inUv.y);
    const float rEllip = length(vec2(taperX, centered.y));
    const float texMod = mix(fSamp.r, fSamp.g, (kind == 1) ? 0.72 : 0.48);
    const float rMask  = 1.0 - smoothstep(0.06, 0.94, rEllip + (texMod - 0.5) * 0.46);
    const float core   = smoothstep(0.20, 0.76, texMod + rMask * 0.32) * rMask;

    // Velocity-based aeration: slow water at crest is more translucent, fast water & splashes are heavy dense white.
    const float aer    = clamp((kind == 1) ? 0.88 : smoothstep(1.2, 9.5, speedM), 0.34, 1.0);
    alpha = clamp(core * lifeEnv * baseOp * mix(0.66, 1.0, aer) * touch * waterFade * nearF * farF, 0.0, 0.82);
    if(alpha <= 0.003)
      discard;

    // Build crisp 3D perturbed normal + heavy volumetric top-to-bottom shading so bills feel weighty, not flat!
    const vec3 upAxis    = normalize(inBasis.xyz);
    const vec3 rightAxis = normalize(cross(toCam, upAxis));
    const vec3 pNorm     = normalize(toCam * 0.68 + rightAxis * (centered.x * 0.48 + n2.x * 0.58)
                                     + upAxis * (centered.y * 0.30 + n2.y * 0.58));
    const float softSh   = mix(0.38, 1.0, sunSh);
    const float ndl      = clamp((dot(pNorm, scene.sunDir) + 0.40) / 1.40, 0.0, 1.0);
    const float volRel   = clamp(0.54 + centered.y * 0.30 + n2.y * 0.34 + n2.x * 0.16, 0.16, 1.22);
    const vec3  massCol  = mix(vec3(0.66, 0.71, 0.76), vec3(1.12, 1.11, 1.09), volRel);
    const vec3  sunLit   = scene.sunColor * (ndl * 0.94 + phase * 0.55) * softSh * sunElev * Fd_Lambert;
    // Sparkling micro-droplet GGX sun glints!
    const float rough    = mix(0.06, 0.34, aer * 0.65);
    const vec3  spec     = materialSpecular(pNorm, toCam, scene.sunDir, vec3(0.025), rough);
    const vec3  glint    = spec * scene.sunColor * max(dot(pNorm, scene.sunDir), 0.0) * softSh * sunElev * 0.95;

    // Neutral photographic whitewater with sculpted 3D weight (zero cyan paint!).
    color = (vec3(0.94, 0.96, 0.98) * massCol * (sunLit + ambBase) + glint) * scene.exposure;
    react = 0.74;
    } else if(kind == 2) {
    // Kind 2: Dense sculpted low-lying plunge boil using 1024^2 lacy foam texture + deep 3D relief shading.
    const float lifeEnv   = smoothstep(0.0, 0.14, age) * (1.0 - smoothstep(0.52, 1.0, age));
    const float waterFade = smoothstep(-20.0, 18.0, inWorldPos.y - waterY);

    const vec2 fUv   = inUv * 0.58 + seedOff + vec2(0.0, -age * 0.18);
    const vec4 fSamp = texture(wfFoamTex, fUv);
    const vec4 fHi   = texture(wfFluidTex, inUv * 0.50 + seedOff * 1.3 + vec2(age * 0.10, -age * 0.24));
    const float froth = fSamp.g * 0.56 + fSamp.r * 0.24 + fHi.g * 0.20;
    const float rMask = 1.0 - smoothstep(0.08, 0.94, rad + (froth - 0.5) * 0.48);
    const float shape = smoothstep(0.26, 0.68, froth + rMask * 0.24) * rMask;

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.50);
    if(alpha <= 0.003)
      discard;

    const float softSh = mix(0.40, 1.0, sunSh);
    const vec2  n2     = fSamp.ba * 2.0 - vec2(1.0);
    const float topLit = clamp(0.48 + centered.y * 0.44 + n2.y * 0.34, 0.0, 1.0);
    const vec3  shade  = mix(vec3(0.62, 0.67, 0.73), vec3(1.14, 1.13, 1.10), topLit);
    const vec3  sunLit = scene.sunColor * (0.64 + 0.92 * phase) * softSh * sunElev * Fd_Lambert;
    color = vec3(0.94, 0.96, 0.98) * shade * (sunLit + ambBase) * scene.exposure;
    react = 0.64;
    } else {
    // Kind 3: Buoyant wispy sunlit volumetric mist (delicate & atmospheric, zero opaque fog balls).
    const float lifeEnv   = smoothstep(0.0, 0.24, age) * (1.0 - smoothstep(0.45, 1.0, age));
    const float waterFade = smoothstep(-14.0, 52.0, inWorldPos.y - waterY);

    const vec2  mUv   = inUv * 0.42 + seedOff + vec2(age * 0.06, -age * 0.10);
    const float wispA = texture(wfFoamTex,  mUv).g;
    const float wispB = texture(wfFluidTex, mUv * 0.85 + vec2(0.37, 0.19)).r;
    const float cloud = wispA * 0.55 + wispB * 0.45;
    const float rMask = 1.0 - smoothstep(0.04, 0.92, rad + (cloud - 0.5) * 0.45);
    const float shape = smoothstep(0.22, 0.82, cloud) * rMask * rMask;

    alpha = clamp(shape * lifeEnv * baseOp * touch * waterFade * nearF * farF, 0.0, 0.085);
    if(alpha <= 0.002)
      discard;

    const float softSh  = mix(0.34, 1.0, sunSh);
    const vec3  sunLit  = scene.sunColor * (0.48 + 1.35 * phase) * softSh * sunElev * Fd_Lambert;
    const float topGrad = mix(0.84, 1.08, clamp(inUv.y, 0.0, 1.0));
    color = vec3(0.91, 0.94, 0.96) * (sunLit + ambBase) * topGrad * scene.exposure;
    react = 0.22;
    }

  const vec4 fog = wpFog(gl_FragCoord.z,gl_FragCoord.xy*scene.screenResInv);
  color = color * fog.a + fog.rgb;

  outColor    = vec4(max(color, vec3(0.0)), alpha);
  outReactive = vec4(react, 0.0, 0.0, alpha);
#endif
  }
