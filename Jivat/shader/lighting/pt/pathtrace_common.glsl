#ifndef PATHTRACE_COMMON_GLSL
#define PATHTRACE_COMMON_GLSL

#include "random.glsl"

const float TMax = 500*100;

struct HitResolve {
  vec4  diff;
  vec3  norm;
  vec3  geom; // the normal of the triangle itself, either side
  float rayT;
  bool  water;
  };

float rayPathTextureLOD(float dist, vec3 dir, vec3 norm) {
  dist /= 500.0;
  float mip = 0;
  mip += log2(dist);
  mip -= log2(abs(dot(dir, norm)));
  return mip;
  }

void rayQueryProceedAlphaTest(in rayQueryEXT rayQuery, inout Random rng) {
  while(rayQueryProceedEXT(rayQuery)) {
    const uint type = rayQueryGetIntersectionTypeEXT(rayQuery,false);
    if(type==gl_RayQueryCandidateIntersectionTriangleEXT) {
      const vec4 d = resolveHit(rayQuery);
      // const bool opaqueHit = (d.a>0.5);
      const bool opaqueHit = (d.a > randf(rng));
      if(opaqueHit)
        rayQueryConfirmIntersectionEXT(rayQuery);
      }
    }
  }

// The ray starts at the surface: a distance to skip along it would also skip a wall that touches the surface there, and
// the wall's far side is culled. Off the own triangle to the side the ray leaves on, so that it is not hit again.
float rayQueryProceedShadow(const vec3 pos, const vec3 geom, const vec3 rayDirection, float tMax, inout Random rngState) {
  const vec3  a         = abs(pos);
  const float eps       = max(0.01, max(a.x, max(a.y, a.z))*1e-6); // above the rounding of world coordinates
  const vec3  rayOrigin = pos + geom*(dot(geom, rayDirection)<0 ? -eps : eps);

  // CullBack due to vegetation
  uint  flags = gl_RayFlagsSkipAABBEXT | gl_RayFlagsCullBackFacingTrianglesEXT;
  float tMin  = 0;

  rayQueryEXT rayQuery;
  rayQueryInitializeEXT(rayQuery, topLevelAS, flags, CM_ShadowCaster,
                        rayOrigin, tMin, rayDirection, tMax);
  rayQueryProceedAlphaTest(rayQuery);
  // rayQueryProceedAlphaTest(rayQuery, rngState);
  if(rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT)
    return 1;
  return 0;
  }

float rayQueryProceedShadow(const vec3 pos, const vec3 geom, const vec3 rayDirection, inout Random rngState) {
  return rayQueryProceedShadow(pos, geom, rayDirection, TMax, rngState);
  }

HitResolve rayQueryProceedPrimary(const vec3 rayOrigin, const vec3 rayDirection, float mipOverride, uint mask, inout Random rngState) {
  // CullBack due to vegetation
  uint  flags = gl_RayFlagsSkipAABBEXT | gl_RayFlagsCullBackFacingTrianglesEXT;
  float tMin  = 0;

  rayQueryEXT rayQuery;
  rayQueryInitializeEXT(rayQuery, topLevelAS, flags, mask,
                        rayOrigin, tMin, rayDirection, TMax);
  rayQueryProceedAlphaTest(rayQuery);
  // rayQueryProceedAlphaTest(rayQuery, rngState);
  if(rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
    HitResolve ret;
    ret.rayT  = TMax;
    ret.diff  = vec4(0);
    ret.norm  = vec3(0);
    ret.geom  = vec3(0);
    ret.water = false;
    return ret;
    }

  const HitDesc hit = pullCommitedHitDesc(rayQuery);

  const float rayT   = rayQueryGetIntersectionTEXT(rayQuery, true);
  const bool  back   = !(rayQueryGetIntersectionFrontFaceEXT(rayQuery, true)); //NOTE: not working on vegetation
  const bool  face   = back && !hit.twoSided;

  const uint  id     = hit.instanceId;
  const uvec3 index  = pullTrinagleIds(id,hit.primitiveId);

  const vec2  uv0    = pullTexcoord(id,index.x);
  const vec2  uv1    = pullTexcoord(id,index.y);
  const vec2  uv2    = pullTexcoord(id,index.z);

  const vec3  nr0    = pullNormal(id,index.x);
  const vec3  nr1    = pullNormal(id,index.y);
  const vec3  nr2    = pullNormal(id,index.z);

  const vec3  b      = hit.baryCoord;
  const vec2  uv     = (b.x*uv0 + b.y*uv1 + b.z*uv2);
  vec3        norm   = (b.x*nr0 + b.y*nr1 + b.z*nr2);

  const mat3x3 matrix = mat3x3(rayQueryGetIntersectionObjectToWorldEXT(rayQuery, true));
  norm = normalize(matrix*norm);
  if(back && hit.flip)
    norm = -norm;

  const vec3 p0   = pullPosition(id,index.x);
  const vec3 e1   = matrix*(pullPosition(id,index.y) - p0);
  const vec3 e2   = matrix*(pullPosition(id,index.z) - p0);

  const float mip    = mipOverride>=0 ? mipOverride : rayPathTextureLOD(rayT,rayDirection,norm);
  const vec4  diff   = hit.crown ? crownColor(uv0) : textureLod(sampler2D(textures[nonuniformEXT(id)], smp),uv,mip);

  HitResolve ret;
  ret.diff  = diff;
  ret.norm  = norm;
  ret.geom  = normalize(cross(e1,e2));
  ret.rayT  = face ? -rayT : rayT;
  ret.water = hit.water;
  return ret;
  }

HitResolve rayQueryProceedPrimary(const vec3 rayOrigin, const vec3 rayDirection, float mipOverride, inout Random rngState) {
  return rayQueryProceedPrimary(rayOrigin, rayDirection, mipOverride, 0xFF, rngState);
  }

#endif