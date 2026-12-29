#ifndef WATER_OPTICS_GLSL
#define WATER_OPTICS_GLSL

// The colour of water by place, as graphics/wateroptics.h lays it out in words. A shader that reads it by place
// declares it before the include:
//   layout(binding = N, std430) readonly buffer WaterOptics { uint opticsWords[]; };
//   #define WATER_OPTICS_MAP

struct WaterMedium {
  vec3 absorption, scattering; // 1/m
  vec3 foam;                   // tint
  };

const float OpticsCellCm = 400.0;

// Water without data (WaterOptics::Water).
WaterMedium plainWater() { return WaterMedium(vec3(0.2, 0.1, 0.05), vec3(0.0), vec3(1.0)); }

#if defined(WATER_OPTICS_MAP)
// Between the middles of four cells, over those with water. The bank counts only where no water is near.
WaterMedium waterMediumAt(vec2 worldXZ) {
  const ivec2 size = ivec2(opticsWords[2], opticsWords[3]);
  const vec2  at   = worldXZ/OpticsCellCm - 0.5 - vec2(ivec2(opticsWords[0], opticsWords[1]));
  if(size.x==0 || any(lessThan(at, vec2(-1.0))) || any(greaterThanEqual(at, vec2(size))))
    return plainWater();
  const ivec2 p = ivec2(floor(at));
  const vec2  f = at - vec2(p);
  WaterMedium m = WaterMedium(vec3(0.0), vec3(0.0), vec3(0.0));
  float sum = 0.0;
  for(int i=0; i<4; ++i) {
    const ivec2 own = ivec2(i&1, i>>1), c = p+own;
    if(any(lessThan(c, ivec2(0))) || any(greaterThanEqual(c, size)))
      continue;
    const uint id   = 4u + uint(c.y*size.x+c.x)*4u;
    const vec4 foam = unpackUnorm4x8(opticsWords[id+3u]);
    const float w   = (own.x==0 ? 1.0-f.x : f.x)*(own.y==0 ? 1.0-f.y : f.y)*foam.a;
    if(w<=0.0)
      continue;
    const vec2 a = unpackHalf2x16(opticsWords[id]), b = unpackHalf2x16(opticsWords[id+1u]), s = unpackHalf2x16(opticsWords[id+2u]);
    m.absorption += w*vec3(a, b.x);
    m.scattering += w*vec3(b.y, s);
    m.foam       += w*foam.rgb;
    sum          += w;
    }
  if(sum<1e-4)
    return plainWater();
  return WaterMedium(m.absorption/sum, m.scattering/sum, m.foam/sum);
  }
#endif

// What a way of len cm through the water leaves of the light.
vec3 waterTransmittance(WaterMedium m, float len) {
  return exp(-(m.absorption+m.scattering)*max(len, 0.0)*0.01);
  }

// The light that the water itself sends back along a way of len cm. It comes from straight above and fades with depth.
// depth: of the way's start under the surface, cm; dirY: how the way goes up; light: what a white surface over the
// water would send.
vec3 waterInscatter(WaterMedium m, float len, float depth, float dirY, vec3 light) {
  const vec3 lost = m.absorption + m.scattering;
  const vec3 fade = max(lost*(1.0-dirY), vec3(1e-4)); // on the way from the surface and back, 1/m
  return m.scattering*exp(-lost*max(depth, 0.0)*0.01)*(1.0-exp(-fade*max(len, 0.0)*0.01))/fade*light*0.25;
  }

#endif
