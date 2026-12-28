float cookieMask(vec3 dir, float cookie) {
  const float a  = -fract(cookie) * (2.0 * M_PI);
  const vec3  l  = vec3(cos(a) * dir.x - sin(a) * dir.z, dir.y, sin(a) * dir.x + cos(a) * dir.z);
  const vec3  g  = vec3(-l.x, l.y, l.z);
  const vec2  uv = vec2(atan(g.z, g.x) / (2.0 * M_PI) + 0.5, acos(clamp(g.y, -1.0, 1.0)) / M_PI);
  switch(int(cookie)) {
    case 1: return textureLod(cookie1, uv, 0).r;
    case 2: return textureLod(cookie2, uv, 0).r;
    case 3: return textureLod(cookie3, uv, 0).r;
    case 4: return textureLod(cookie4, uv, 0).r;
    }
  return 1.0;
  }

// Dual-lobe Henyey-Greenstein phase function (integrates to 1.0 over 4*pi):
// crisp 80% forward Mie aureole around the flame + 20% isotropic air haze (avoids muddy wall veil).
float dualPhase(float cosTheta, float g) {
  const float inv4Pi = 1.0 / (4.0 * M_PI);
  const float g2     = g * g;
  const float denom  = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
  const float hg     = (1.0 - g2) * inv4Pi / (denom * sqrt(denom));
  return 0.80 * hg + 0.20 * inv4Pi;
  }

#if defined(VIRTUAL_SHADOW)
const float OmniZk = 0.0309278; // matches light.frag vsmApplyProjective: k = zNear / (zFar - zNear)

float vsmOmniVis(uint lightId, vec3 P, float R, vec2 atlasInv, float indoor) {
  const uint face  = vsmLightDirToFace(P);
  const uint pageD = pageTblOmni[lightId * 6u + face];
  // An unallocated +Y sky face (face 2) on an outdoor lamp is open night sky; unallocated horizontal/indoor
  // faces were never visible on screen (behind solid walls/ceilings) and stay shadowed to prevent wall leaks.
  if((pageD & 0xFu) == 0u)
    return (face == 2u && indoor < 0.5) ? 1.0 : 0.0;
  const vec2  org = vec2(unpackVsmPageId(pageD >> 16u) * VSM_PAGE_SIZE);
  const float sz  = float((pageD & 0xFu) * VSM_PAGE_SIZE);
  const vec3  Pf  = vsmMapDirToFace(P, face);
  if(Pf.z <= 1e-3)
    return 1.0;
  const vec2  t   = clamp(((Pf.xy / Pf.z) * 0.5 + 0.5) * sz, vec2(0.5), vec2(sz - 0.5));
  const float z   = textureLod(pageData, (org + t) * atlasInv, 0.0).r;
  if(z <= 0.0)
    return 1.0;
  const float occ  = (OmniZk / (z + OmniZk)) * R;
  const float bias = 2.0 + (1.2 / sz) * Pf.z;
  return (occ < Pf.z - bias) ? 0.0 : 1.0;
  }
#endif
