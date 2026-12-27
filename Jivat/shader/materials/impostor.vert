#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_GOOGLE_include_directive : enable

#include "impostor_common.glsl"

layout(location = 0) out vec3 centeredPosition;
layout(location = 1) flat out vec3 centeredEye;
layout(location = 2) flat out uint instanceId;
layout(location = 3) flat out mat3 normalTransform;

void main() {
  const vec2 corners[6] = vec2[6](
    vec2(-1,-1), vec2(1,-1), vec2(1,1),
    vec2(-1,-1), vec2(1,1), vec2(-1,1));
  instanceId = uint(gl_InstanceIndex);
  const mat4 transform = instances[instanceId].objectToWorld;
  const vec3 center = (transform * vec4(push.centerRadius.xyz, 1)).xyz;
  const mat3 toObject = inverse(mat3(transform));
  const vec3 eye = toObject * (scene.camPos - center) / push.centerRadius.w;
  const mat3 basis = impostorBasis(normalize(eye));
  // The square round the capture sphere is mostly empty for a tall narrow tree, and every empty pixel samples three
  // captures. The card keeps the outline of the mesh's box as the eye sees it on the card's plane.
  const float eyeDist = length(eye);
  vec2 lo = vec2(-1), hi = vec2(1);
  if(eyeDist>2.0) {
    lo = vec2(1); hi = vec2(-1);
    for(uint i=0u; i<8u; ++i) {
      const vec3 p = mix(-push.halfExtent.xyz, push.halfExtent.xyz, notEqual(uvec3(i) & uvec3(1,2,4), uvec3(0)));
      const vec2 at = vec2(dot(basis[0], p), dot(basis[1], p)) * (eyeDist/(eyeDist - dot(basis[2], p)));
      lo = min(lo, at);
      hi = max(hi, at);
      }
    // Filtering spreads the silhouette by a texel of the mip, which is a texel of the capture or a pixel.
    const float texel = 2.0/96.0;
    const float pixel = 2.0*eyeDist/max(abs(scene.project[1][1])*float(scene.screenRes.y), 1.0);
    const float pad   = 2.0*max(texel, pixel);
    lo = max(lo - pad, vec2(-1));
    hi = min(hi + pad, vec2(1));
    }
  const vec2 corner = mix(lo, hi, corners[gl_VertexIndex]*0.5 + 0.5);
  centeredPosition = basis[0]*corner.x + basis[1]*corner.y;
  centeredEye = eye;
  normalTransform = transpose(toObject);
  const vec3 world = center + mat3(transform) * (centeredPosition * push.centerRadius.w);
  gl_Position = scene.viewProject * vec4(world, 1);
  // The rasterized depth is that of the capture sphere's front, on the same eye rays: the pixel writes its own depth
  // behind it (depth_greater), so what is already nearer rejects the card before the captures are sampled.
  float front = 0.0;
  if(eyeDist>1.0) {
    const vec4 clip = scene.viewProject * vec4(mix(scene.camPos, world, (eyeDist - 1.0)/eyeDist), 1);
    if(clip.w>0.0)
      front = max(clip.z/clip.w, 0.0);
    }
  gl_Position.z = front*gl_Position.w;
  }
