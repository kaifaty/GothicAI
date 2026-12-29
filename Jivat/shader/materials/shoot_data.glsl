#ifndef SHOOT_DATA_GLSL
#define SHOOT_DATA_GLSL

// Each table entry points at a complete, validated ShootData file. Ordinary
// paged IDs have bit 31 set, but their 64 KiB slots never reach bit 30.
layout(binding = SHOOT_BINDING, std430) readonly buffer ShootDataBuf { uint shootWords[]; };

// The same ceiling and camera/sun budget apply to every representation.
// Keep the full binding at equality and blend only inside the safe interval.
float crownWeight(uint skin, uint error, uint limits, bool previous) {
  const float weight = float(skin>>24u)/255.0;
  const float limit = unpackHalf2x16(limits)[previous ? 1 : 0];
  const float shift = float(error)*(1.0/32.0);
  if(error==4095u || !(shift<limit))
    return weight;
  return mix(step(0.5,weight),weight,smoothstep(0.5*limit,limit,shift));
  }

uint shootMotionError(uint placement) {
  const uint tag = shootWords[placement+13u];
  return (tag>>20u)==0x435u ? ((tag>>8u)&4095u) : 4095u;
  }

bool isShootId(uint id) {
#if defined(NO_FIELDS)
  // ClusterShoots::hasFields: no asset of the scene has any, and the code for them only holds registers.
  return false;
#else
  return (id & 0xc0000000u) == 0xc0000000u;
#endif
  }

uint shootBase(uint id) {
  return shootWords[(id >> 25u) & 31u];
  }

uint shootPlacement(uint id) {
  const uint base = shootBase(id);
  return base + shootWords[base + 5u] + ((id >> 12u) & 8191u) * 28u;
  }

uint fieldDirectory(uint id) {
  const uint base = shootBase(id);
  const uint dir = base + shootWords[base+7u] - 1u - shootWords[base+4u];
  return base + shootWords[dir + ((id >> 12u) & 8191u)];
  }

// ShootData::isClosed: the back of a triangle never shows. ClusterShoots::add puts it where the file has its magic.
bool isClosedShoot(uint id) {
  return shootWords[shootBase(id)]==1u;
  }

const uint SHOOT_THINNED = 8u;

bool densityVersion(uint version) {
  return version>=2u && version<SHOOT_THINNED;
  }

bool hasShootField(uint id) {
  return densityVersion(shootWords[shootBase(id)+1u]);
  }

bool sparseField(uint id) {
  return hasShootField(id) && shootWords[shootBase(id)+1u]>=3u;
  }

bool hasShootParts(uint id) {
  return hasShootField(id) && shootWords[shootBase(id)+1u]>=4u;
  }

const uint SHOOT_PARTS = 128u;

// Field IDs store the prefix of parts owned by the triangle queue in bits
// 2..8. A partial shoot always uses the finest field, including for the sun.
uint fieldPrefix(uint id) {
  return (id>>2u)&127u;
  }

// Field queues reuse the otherwise unused low group bits for the selected
// level. This never changes the identity of a near triangle group.
uint shootField(uint id) {
  const uint p = fieldDirectory(id);
  return sparseField(id) ? p+shootWords[p+(id&3u)] : p;
  }

uint shootGroup(uint id) {
  const uint base = shootBase(id);
  return base + shootWords[base + 7u] + (shootWords[shootPlacement(id) + 14u] + (id & 4095u)) * 8u;
  }

vec3 shootXYZ(uint at) {
  return uintBitsToFloat(uvec3(shootWords[at], shootWords[at + 1u], shootWords[at + 2u]));
  }

mat3 shootBasis(uint at) {
  return transpose(mat3(shootXYZ(at), shootXYZ(at + 4u), shootXYZ(at + 8u)));
  }

vec3 shootOrigin(uint at) {
  return uintBitsToFloat(uvec3(shootWords[at + 3u], shootWords[at + 7u], shootWords[at + 11u]));
  }

vec3 shootPoint(uint at, vec3 p) {
  return shootBasis(at) * p + shootOrigin(at);
  }

vec3 shootVector(uint at, vec3 n) {
  return normalize(transpose(inverse(shootBasis(at))) * n);
  }

#endif
