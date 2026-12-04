#version 460
#extension GL_ARB_separate_shader_objects : enable

// Front-depth prepass for Log-Transmittance WBOIT hair: records the closest hair-core depth per pixel
// so the accumulation pass weights fragments by distance behind the frontmost visible strand (dz >= 0),
// suppressing deep back-of-head strands without FP16 overflow or opaque skull-silhouette seams.
layout(location = 2) in vec4 inStrand; // y: cover
layout(location = 6) in vec4 inAa;     // z: cross (-1..1)

void main() {
  const float c2      = clamp(inAa.z * inAa.z, 0.0, 1.0);
  const float cylProf = sqrt(max(1.0 - 0.85 * c2, 0.0));
  const float alpha   = clamp(inStrand.y * cylProf, 0.0, 0.96);
  if(alpha < 0.22)
    discard;
  }
