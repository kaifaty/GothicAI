#version 450
#extension GL_GOOGLE_include_directive : enable
#include "scene.glsl"
#include "common.glsl"

layout(binding = 0, std140) uniform UboScene { SceneDesc scene; };
layout(binding = 1) uniform sampler2D radiance;
layout(binding = 2) uniform sampler2D transmission;
layout(binding = 3) uniform sampler2D sceneColor;
layout(binding = 4) uniform sampler2D sceneDepth;

layout(binding = 5) uniform sampler2D diffuseLight;
layout(binding = 6) uniform sampler2D diffuseOptics;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outReactive;

// A quadratic B-spline over three texels has weights
// .5*(.5-f)^2, .75-f^2, .5*(.5+f)^2 for distance f from the nearest
// centre. Split the middle weight across the two linear samples on each
// axis. Four hardware taps then reconstruct the entire 3x3 footprint.
vec4 reconstruct(sampler2D source, vec4 uv) {
  return .25*(textureLod(source,uv.xy,0.)+textureLod(source,uv.zy,0.)+
              textureLod(source,uv.xw,0.)+textureLod(source,uv.zw,0.));
  }

// Accumulate optical depth before extinction. At depth discontinuities
// reject taps belonging to the other side of a rock, swimmer or prop.
void layer(sampler2D radianceMap, sampler2D opticsMap, ivec2 pixel, float z, int stride,
           inout vec4 light, inout vec4 optics) {
  ivec2 extent = textureSize(radianceMap,0);
  int offset = stride/2;
  vec2 coord = (vec2(pixel)-float(offset))/float(stride);
  ivec2 center = ivec2(floor(coord+.5));
  vec2 delta = coord-vec2(center);
  vec4 d = .5+vec4(-delta,delta);
  vec4 uv = (vec4(center,center)+.5+vec4(-1.,-1.,1.,1.)*d*d)/vec4(extent,extent);
  vec4 filtered = reconstruct(radianceMap,uv);
  // All weights and optical depths are nonnegative. Empty support needs
  // neither depth rejection nor a fetch from the refraction buffer.
  if(filtered.a==0.)
    return;

  // Keep the same spline at depth edges. Reverting to bilinear here
  // makes the coarse grid visible across a pool seen at grazing angles.
  float tolerance = max(6.,z*.015);
  vec3 wx = vec3(.5*d.x*d.x,.75-delta.x*delta.x,.5*d.z*d.z);
  vec3 wy = vec3(.5*d.y*d.y,.75-delta.y*delta.y,.5*d.w*d.w);
  float weight = 0.;
  float weights[9];
  for(int i=0;i<9;++i) {
    ivec2 p = clamp(center+ivec2(i%3,i/3)-1,ivec2(0),extent-1);
    ivec2 full = min(p*stride+offset,scene.screenRes-1);
    float dz = abs(linearDepth(texelFetch(sceneDepth,full,0).r,scene.clipInfo)-z);
    weights[i] = wx[i%3]*wy[i/3]*(1.-smoothstep(tolerance,tolerance*2.,dz));
    weight += weights[i];
    }
  if(weight>=.9999) {
    light += filtered;
    optics += reconstruct(opticsMap,uv);
    return;
    }
  // Fade if only a sliver of matching background remains.
  float norm = 1./max(weight,.125);
  for(int i=0;i<9;++i) {
    ivec2 p = clamp(center+ivec2(i%3,i/3)-1,ivec2(0),extent-1);
    float w = weights[i]*norm;
    light += texelFetch(radianceMap,p,0)*w;
    optics += texelFetch(opticsMap,p,0)*w;
    }
  }

void main() {
  ivec2 pixel = ivec2(gl_FragCoord.xy);
  float z = linearDepth(texelFetch(sceneDepth,pixel,0).r,scene.clipInfo);
  vec4 sum = vec4(0.), optics = vec4(0.);
  layer(radiance,transmission,pixel,z,3,sum,optics);
  if(textureSize(diffuseLight,0)!=ivec2(1))
    layer(diffuseLight,diffuseOptics,pixel,z,5,sum,optics);
  float tau = sum.a;
  if(tau<.0001)
    discard;

  // One extinction and one refraction for the visible column of water.
  float transmitted = exp(-tau);
  float alpha = 1.0-transmitted;
  vec3 color = sum.rgb*(alpha/tau);
  float bend = transmitted*(1.0-exp(-optics.z));
  if(bend>.002) {
    vec2 uv = gl_FragCoord.xy*scene.screenResInv;
    vec2 offset = optics.xy/optics.z;
    vec2 target = uv+offset;
    vec2 border = min(target,1.0-target);
    offset *= smoothstep(.0,.018,min(border.x,border.y));
    target = uv+offset;
    float z = linearDepth(textureLod(sceneDepth,target,0).r,scene.clipInfo);
    if(z*.01>=optics.w/optics.z) {
      color += textureLod(sceneColor,target,0).rgb*bend;
      alpha += bend;
      }
    }
  outColor = vec4(color,alpha);
  outReactive = vec4(.84*alpha,0,0,alpha);
  }
