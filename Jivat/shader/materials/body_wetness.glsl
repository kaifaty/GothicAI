#ifndef BODY_WETNESS_GLSL
#define BODY_WETNESS_GLSL

// Water on characters (graphics/bodywetness.h): the word of the instance, the height in the rest pose, the look.

// word: the instance's 16 bits. restBits: Resources::VertexA::color, the height over the soles in 0.01 cm; without one a vertex is wet only with the whole body.
float bodyWetAt(uint word, uint restBits) {
  if(word==0u)
    return 0.0;
  const float height = min(float(restBits & 0xFFFFu)*0.01, 250.0);
  const float line   = float(word & 0xFFu);
  return float(word >> 8u)/255.0*(1.0 - smoothstep(line-2.0, line+6.0, height)); // cloth draws it up a little
  }

// Fabric soaks and darkens, leather less, metal and skin only get a film. What is dry again is as it was.
void applyBodyWetness(float wet, bool skin, inout vec3 albedo, inout vec4 orm) {
  if(wet<=0.004)
    return;
  const bool  own    = orm.a>0.5;
  const float rough  = own ? orm.g : 0.92;
  const float metal  = own && !skin ? orm.b : 0.0;
  const float porous = skin ? 0.1 : smoothstep(0.25, 0.65, rough)*(1.0-metal);
  const float k      = wet*porous;
  albedo = pow(max(albedo, vec3(1e-4)), vec3(1.0+0.35*k))*(1.0-0.32*k);
  orm.g  = mix(rough, min(rough, mix(0.15, 0.34, porous)), 0.9*wet);
  if(!own)
    orm.a = 1.0;
  }
#endif
