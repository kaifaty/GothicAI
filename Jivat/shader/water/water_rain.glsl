#ifndef WATER_RAIN_GLSL
#define WATER_RAIN_GLSL

// Rings of raindrops on water (graphics/waterrain.h). Drops come in three generations a third of a cycle apart. A generation
// lies in a frame that goes with the current. Its drops are born and die within its cycle and the next one is another,
// so nothing repeats and nothing jumps.

const float RainCycle = 0.96;  // s; an hour, after which the time starts anew, has a whole number of them
const float RainLife  = 0.7;   // s, of a drop's rings
const float RainPace  = 0.26;  // m/s, how fast they widen
const float RainWave  = 0.07;  // m, from crest to crest
const float RainReach = 1.5;   // crests to either side of the front
const float RainCell  = 0.4;   // m; one drop a generation. The rings stay under 3/4 of it from their middle
const float RainSlope = 0.75;  // of the steepest ring
const float RainCrown = 0.03;  // m, the white crown where a drop has just fallen
const float RainFlash = 0.1;   // s, how long it stands
const float RainFine  = 0.02;  // m a pixel, up to which the rings keep their own size
const float RainSizes = 5.0;   // times that they double with the distance

uint rainHash(int x, int z, uint generation) {
  uint n = (uint(x)*1597334677u) ^ (uint(z)*3812015801u) ^ (generation*2798796415u);
  n = (n ^ (n >> 15u))*2246822519u;
  n = (n ^ (n >> 13u))*3266489917u;
  return n ^ (n >> 16u);
  }

float rainPart(uint h, uint shift) { return float((h >> shift) & 0xFFu)/256.0; }

// The slope outwards at r metres from where a drop fell age seconds ago.
float rainRing(float r, float age) {
  if(age<=0.0 || age>=RainLife)
    return 0.0;
  const float off = (r - RainPace*age)/RainWave;
  if(abs(off)>=RainReach)
    return 0.0;
  const float fade = 1.0 - age/RainLife;
  const float edge = 1.0 - off*off/(RainReach*RainReach);
  return sin(6.2831853*off)*edge*edge*fade*sqrt(fade)*min(age*16.0, 1.0)*min(r/RainWave, 1.0);
  }

// The slope of the water along x and z, and the white of the crowns 0..1.
// at: m; current: m/s; share: of the cells that get a drop.
vec3 rainRings(vec2 at, vec2 current, float timeSec, float share) {
  vec2  slope = vec2(0.0, 0.0);
  float crown = 0.0;
  for(int g=0; g<3; ++g) {
    const float t     = timeSec/RainCycle + float(g)/3.0;
    const float cycle = floor(t);
    const float since = (t - cycle)*RainCycle;
    const vec2  p     = at - current*(since - 0.5*RainCycle);
    const float qx    = p.x/RainCell, qz = p.y/RainCell;
    const int   cx    = int(floor(qx)), cz = int(floor(qz));
    // rings reach only the neighbours on the nearer side
    const int   nx    = qx-floor(qx)<0.5 ? -1 : 1, nz = qz-floor(qz)<0.5 ? -1 : 1;
    for(int i=0; i<4; ++i) {
      const int  x = cx + ((i&1)!=0 ? nx : 0), z = cz + ((i&2)!=0 ? nz : 0);
      const uint h = rainHash(x, z, uint(cycle)*3u + uint(g));
      if(rainPart(h, 0u)>=share)
        continue;
      const float dx  = (qx - float(x) - 0.25 - 0.5*rainPart(h, 8u))*RainCell;
      const float dz  = (qz - float(z) - 0.25 - 0.5*rainPart(h, 16u))*RainCell;
      const float r   = sqrt(dx*dx + dz*dz);
      const float age = since - rainPart(h, 24u)*(RainCycle - RainLife);
      const float s   = rainRing(r, age)*RainSlope*(0.55 + 0.45*rainPart(h, 4u))/max(r, 0.001);
      slope += vec2(dx, dz)*s;
      if(age>0.0 && age<RainFlash && r<RainCrown)
        crown = max(crown, (1.0 - r*r/(RainCrown*RainCrown))*(1.0 - age/RainFlash));
      }
    }
  return vec3(slope.x, slope.y, crown);
  }

// The same for a pixel that covers footprint metres. Rings finer than pixels would only flicker, so farther ones are drawn
// twice, four times and so on as large: on the screen they stay as large and as many, and the far water boils too.
vec3 rainSeen(vec2 at, vec2 current, float timeSec, float share, float footprint) {
  const float size  = log2(max(footprint/RainFine, 1.0));
  const float own   = floor(size);
  if(own>=RainSizes)
    return vec3(0.0, 0.0, 0.0);
  const float other = smoothstep(0.5, 1.0, size - own);
  const float k     = exp2(own);
  const float weak  = pow(0.85, own);
  vec3 rings = vec3(0.0, 0.0, 0.0);
  if(other<1.0)
    rings += rainRings(at/k, current/k, timeSec, share)*((1.0 - other)*weak);
  if(other>0.0 && own+1.0<RainSizes)
    rings += rainRings(at/(2.0*k) + vec2(37.0, 37.0), current/(2.0*k), timeSec, share)*(other*weak*0.85);
  // Near the camera the drops of a crown are particles, a white spot there would look like snow.
  rings.z *= smoothstep(0.4*RainFine, 1.2*RainFine, footprint);
  return rings;
  }

#if defined(WATER_RAIN_SCENE)
const float RainDulls  = 0.3;  // of the reflection, that full rain takes
const float RainWhite  = 0.35; // of a crown over the water
const int   RainGrid   = 64;
const float RainGridCm = 75.0;

// How open the sky is over the water, 0 under a bridge. Beyond the map it is open.
float rainOpen(vec2 worldXZ) {
  const vec2  at  = worldXZ/RainGridCm - 0.5;
  const ivec2 p   = ivec2(floor(at));
  const ivec2 rel = p - ivec2(scene.waterRain.zw);
  if(any(lessThan(rel, ivec2(0))) || any(greaterThanEqual(rel, ivec2(RainGrid-1))))
    return 1.0;
  const vec2 f = at - vec2(p);
  float roof = 0.0;
  for(int i=0; i<4; ++i) {
    const ivec2 own = ivec2(i&1, i>>1), c = (p+own) & (RainGrid-1);
    const uint  id  = uint(c.y*RainGrid + c.x);
    if((scene.waterRoof[id>>7u][(id>>5u)&3u] & (1u << (id&31u)))!=0u)
      roof += (own.x==0 ? 1.0-f.x : f.x)*(own.y==0 ? 1.0-f.y : f.y);
    }
  return 1.0 - smoothstep(0.25, 0.75, roof);
  }

// The rain on the water here, 0..1.
float rainOnWater(vec2 worldXZ) {
  return scene.waterRain.x>0.0 ? scene.waterRain.x*rainOpen(worldXZ) : 0.0;
  }
#endif

#endif
