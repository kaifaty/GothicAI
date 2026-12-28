#ifndef GRASS_FLORA_GLSL
#define GRASS_FLORA_GLSL

// GrassAuto v2 procedural botanical species (reports/render-features/2026-12-04-grass-auto-v2/README.md):
//   GrassKindFlower  (3): wildflower stalk + multi-petal procedural SDF blossom card (daisy, buttercup, clover, poppy/cornflower)
//   GrassKindFern    (4): arched pinnate woodland & swamp fern frond (paired serrated leaflets + midrib + SSS)
//   GrassKindCattail (5): tall marsh/swamp cattail reed with velvety dark brown cylindrical head + pointed apical spike

const uint  GrassKindFlower        = 3u;
const uint  GrassKindFern          = 4u;
const uint  GrassKindCattail       = 5u;

const float GrassCattailHeightStep = 0.50;  // cm per height byte (matches Grass::CattailHeightStep)

const float GrassFlowerStemWidth   = 0.48;  // cm
const float GrassFlowerCardWidth   = 4.60;  // cm (natural 3.5..4.6 cm wildflower head diameter)
const float GrassFlowerHeadFrom    = 0.74;  // share of height where blossom starts

const float GrassFernBaseWidth     = 1.40;  // cm (stem base)
const float GrassFernMaxWidth      = 15.5;  // cm (widest frond span)

const float GrassCattailStemWidth  = 0.90;  // cm
const float GrassCattailHeadWidth  = 2.65;  // cm (velvety brown cylinder diameter)
const float GrassCattailHeadFrom   = 0.72;
const float GrassCattailHeadTo     = 0.92;

// Shared height step helper across grass.vert & grass_cull.comp.
float grassKindHeightStep(uint kind) {
  if(kind == GrassKindEar)
    return GrassEarHeightStep;
  if(kind == GrassKindCattail)
    return GrassCattailHeightStep;
  return 0.25;
  }

// Shared maximum strip width for conservative GPU culling bounds (grass_cull.comp).
float grassFloraMaxWidth(uint kind) {
  if(kind == GrassKindFlower)
    return 26.0; // covers 3D wildflowers, broadleaf clover/plantain rosettes, and grass panicles
  if(kind == GrassKindFern)
    return 38.0; // covers 6-frond 3D shuttlecock woodland/swamp fern rosette
  if(kind == GrassKindCattail)
    return 24.0; // covers 3D cattail stalk + fanning sword leaves
  return 0.0;
  }

// Map Grass::Blade species (tint 0..15) to 4x2 Blender Cycles PBR flora atlas cell (0..7):
//   0: oxeye daisy, 1: buttercup, 2: red clover, 3: cornflower,
//   4: red poppy,   5: broadleaf clover/plantain, 6: yarrow umbel, 7: wild grass panicle
int grassFlora3dCell(uint sp) {
  if(sp <= 1u) return 0;
  if(sp <= 3u) return 6;
  if(sp <= 7u) return 1;
  if(sp <= 9u) return 2;
  if(sp <= 11u) return 5;
  if(sp == 13u) return 4;
  if(sp == 15u) return 7;
  return 3;
  }

#if defined(GRASS_FLORA_SHAPE)
struct GrassFloraVertex {
  int   k;
  float t;
  float side;
  float width;
  vec2  cardUV; // u in [-1..1] across width, v in [0..1] along feature
  };

GrassFloraVertex grassFlowerVertex(int vertex, int n, float stemW, float headW) {
  GrassFloraVertex r;
  const bool single = (vertex >> 1) >= n;
  if(n == 1) {
    r.k      = single ? 0 : 1;
    r.t      = r.k == 0 ? 0.0 : 1.0;
    r.side   = single ? 0.0 : ((vertex & 1) == 0 ? -0.5 : 0.5);
    r.width  = r.k == 0 ? stemW : headW;
    r.cardUV = vec2(r.side * 2.0, r.k == 0 ? -0.5 : 0.75);
    return r;
    }
  r.k    = min(vertex >> 1, n);
  r.side = single ? 0.0 : ((vertex & 1) == 0 ? -0.5 : 0.5);
  // Node layout: 0=root, 1=upper stem just under calyx, 2=blossom bottom, 3=blossom mid-top, 4=blossom apex.
  // v in [-2..-1]: constant-width stalk (n==4); v in [-1..0]: linearly widening stemW->headW transition (all LODs).
  if(n == 4) {
    if(r.k == 0)      { r.t = 0.00; r.width = stemW;         r.cardUV = vec2(r.side * 2.0, -2.00); }
    else if(r.k == 1) { r.t = 0.72; r.width = stemW * 0.84;  r.cardUV = vec2(r.side * 2.0, -1.00); }
    else if(r.k == 2) { r.t = 0.74; r.width = headW;         r.cardUV = vec2(r.side * 2.0,  0.00); }
    else if(r.k == 3) { r.t = 0.97; r.width = headW;         r.cardUV = vec2(r.side * 2.0,  0.90); }
    else              { r.t = 1.00; r.width = headW * 0.35;  r.cardUV = vec2(0.0,           1.00); }
    } else if(n == 3) {
    if(r.k == 0)      { r.t = 0.00; r.width = stemW;         r.cardUV = vec2(r.side * 2.0, -1.00); }
    else if(r.k == 1) { r.t = 0.72; r.width = headW;         r.cardUV = vec2(r.side * 2.0,  0.00); }
    else if(r.k == 2) { r.t = 0.96; r.width = headW;         r.cardUV = vec2(r.side * 2.0,  0.90); }
    else              { r.t = 1.00; r.width = headW * 0.35;  r.cardUV = vec2(0.0,           1.00); }
    } else {
    if(r.k == 0)      { r.t = 0.00; r.width = stemW;         r.cardUV = vec2(r.side * 2.0, -1.00); }
    else if(r.k == 1) { r.t = 0.74; r.width = headW;         r.cardUV = vec2(r.side * 2.0,  0.00); }
    else              { r.t = 1.00; r.width = headW * 0.40;  r.cardUV = vec2(0.0,           1.00); }
    }
  return r;
  }

GrassFloraVertex grassFernVertex(int vertex, int n, float baseW, float maxW) {
  GrassFloraVertex r;
  r.k    = min(vertex >> 1, n);
  r.t    = float(r.k) / float(n);
  r.side = r.k == n ? 0.0 : ((vertex & 1) == 0 ? -0.5 : 0.5);
  // Elliptical pinnate frond envelope: narrow stem at base, broadest at t~0.38, pointed tip at t=1.
  const float env = sin(pow(clamp(r.t, 0.0, 1.0), 0.72) * 3.14159265);
  r.width  = mix(baseW, maxW, env);
  r.cardUV = vec2(r.side * 2.0, r.t);
  return r;
  }

GrassFloraVertex grassCattailVertex(int vertex, int n, float stemW, float headW) {
  GrassFloraVertex r;
  const bool single = (vertex >> 1) >= n;
  r.k    = min(vertex >> 1, n);
  r.side = single ? 0.0 : ((vertex & 1) == 0 ? -0.5 : 0.5);
  if(n == 4) {
    if(r.k == 0)      { r.t = 0.00; r.width = stemW;         r.cardUV = vec2(r.side * 2.0, 0.00); }
    else if(r.k == 1) { r.t = 0.70; r.width = stemW * 0.85;  r.cardUV = vec2(r.side * 2.0, 0.70); }
    else if(r.k == 2) { r.t = 0.74; r.width = headW;         r.cardUV = vec2(r.side * 2.0, 0.74); }
    else if(r.k == 3) { r.t = 0.92; r.width = headW;         r.cardUV = vec2(r.side * 2.0, 0.92); }
    else              { r.t = 1.00; r.width = stemW * 0.30;  r.cardUV = vec2(0.0,          1.00); }
    } else if(n == 3) {
    if(r.k == 0)      { r.t = 0.00; r.width = stemW;         r.cardUV = vec2(r.side * 2.0, 0.00); }
    else if(r.k == 1) { r.t = 0.73; r.width = headW;         r.cardUV = vec2(r.side * 2.0, 0.73); }
    else if(r.k == 2) { r.t = 0.92; r.width = headW;         r.cardUV = vec2(r.side * 2.0, 0.92); }
    else              { r.t = 1.00; r.width = stemW * 0.30;  r.cardUV = vec2(0.0,          1.00); }
    } else {
    r.t      = float(r.k) / float(n);
    r.width  = (r.t >= 0.65 && r.t <= 0.95) ? headW : stemW;
    r.cardUV = vec2(r.side * 2.0, r.t);
    }
  return r;
  }
#endif

#if defined(GRASS_FLORA_PIXEL)
// Procedural SDF for meadow & woodland wildflower heads (inEar: x=u[-1..1], y=v[-1..1], z=close[0..1], w=species0..15).
bool grassFlowerCard(vec4 f, vec3 groundCol, out vec3 colOut, out float roughOut, out float throughOut) {
  colOut     = groundCol;
  roughOut   = 0.74;
  throughOut = 0.68;

  const float u     = f.x;
  const float v     = f.y;
  const float close = f.z;
  const int   sp    = int(f.w + 0.5);

  // Below the blossom head: continuous constant-width stalk across all LODs (fixes floating blossoms).
  // v <= -1.0: constant-width stemW stalk (n==4); v in (-1..0): linear stemW->headW trapezoid (all LODs).
  if(v < 0.0) {
    const float halfU = v <= -1.0 ? 0.86 : (0.86 / mix(8.0, 1.0, -v));
    if(abs(u) > halfU)
      return false;
    const float cyl   = sqrt(max(1.0 - (u / halfU) * (u / halfU), 0.10));
    const float stemT = v <= -1.0 ? (v + 2.0) : (1.0 + v);
    const float rootK = mix(0.45, 1.0, smoothstep(0.0, 0.55, stemT));
    colOut     = groundCol * vec3(0.68, 0.96, 0.56) * ((0.76 + 0.24 * cyl) * rootK);
    roughOut   = 0.76;
    throughOut = 0.52;
    return true;
    }

  // Blossom head coordinates centered at (0, 0.50), normalized radius in [0..1].
  const vec2  p = vec2(u, (v - 0.50) * 2.0);
  const float r = length(p);
  const float a = atan(p.y, p.x);

  // Mid/far LOD: soft circular flower fleck without aliasing petals.
  if(close < 0.15) {
    if(r > 0.85)
      return false;
    }

  // Select Gothic-authentic natural Central European botanical species palette (earthy, slightly muted for AgX).
  vec3  petalCol  = vec3(0.76, 0.74, 0.65); // 0..3: wild chamomile / oxeye daisy (soft warm ivory)
  vec3  centerCol = vec3(0.72, 0.48, 0.10);
  float petals    = 8.0;
  float petalAmp  = 0.24;
  float diskR     = 0.30;

  if(sp >= 4 && sp <= 7) {
    // Meadow buttercup / marsh marigold (muted satin meadow gold)
    petalCol  = mix(vec3(0.72, 0.55, 0.10), vec3(0.78, 0.62, 0.14), float(sp - 4) * 0.33);
    centerCol = vec3(0.46, 0.28, 0.05);
    petals    = 5.0;
    petalAmp  = 0.20;
    diskR     = 0.22;
    roughOut  = 0.54; // buttercups have a slight waxy satin sheen
    } else if(sp >= 8 && sp <= 11) {
    // Wild clover / meadow knapweed (muted dusty heather-mauve)
    petalCol  = mix(vec3(0.48, 0.31, 0.42), vec3(0.40, 0.34, 0.54), float(sp - 8) * 0.33);
    centerCol = vec3(0.28, 0.18, 0.30);
    petals    = 7.0;
    petalAmp  = 0.18;
    diskR     = 0.28;
    } else if(sp >= 12) {
    if((sp & 1) == 0) {
      // Field chicory / cornflower (muted dusty slate-blue)
      petalCol  = vec3(0.26, 0.36, 0.56);
      centerCol = vec3(0.16, 0.20, 0.32);
      petals    = 7.0;
      petalAmp  = 0.26;
      diskR     = 0.24;
      } else {
      // Wild red poppy (earthy velvety crimson with dark heart)
      petalCol  = vec3(0.56, 0.14, 0.10);
      centerCol = vec3(0.08, 0.06, 0.05);
      petals    = 4.0;
      petalAmp  = 0.14;
      diskR     = 0.24;
      }
    }

  const float rot    = float(sp) * 0.91;
  const float wave   = 0.5 + 0.5 * cos(a * petals + rot);
  const float maxR   = mix(0.82, (1.0 - petalAmp) + petalAmp * pow(wave, 0.65), close);
  if(r > maxR) {
    // Upper stalk & tiny green calyx connecting seamlessly into the lower edge of the blossom (no floating gap)
    if(v < 0.34 && abs(u) < mix(0.11, 0.08, v * 3.0)) {
      const float cyl = sqrt(max(1.0 - (u / 0.11) * (u / 0.11), 0.15));
      colOut     = groundCol * vec3(0.64, 0.92, 0.52) * (0.76 + 0.24 * cyl);
      roughOut   = 0.74;
      throughOut = 0.45;
      return true;
      }
    return false;
    }

  // Soft petal shading: brighter toward tips, subtle radial crease between petals, distinct pollen heart.
  const float crease = mix(0.84, 1.06, wave);
  const float tipLit = mix(0.86, 1.08, smoothstep(diskR, maxR, r));
  const float heart  = 1.0 - smoothstep(diskR * 0.72, diskR * 1.15, r);
  colOut = mix(petalCol * (crease * tipLit), centerCol * (0.85 + 0.30 * sin(r * 28.0)), heart * mix(0.45, 1.0, close));
  return true;
  }

// Procedural SDF for arched pinnate woodland & swamp fern fronds (inEar: x=u[-1..1], y=t[0..1], z=close[0..1], w=seed).
bool grassFernCard(vec4 f, vec3 groundCol, out vec3 colOut, out float roughOut, out float throughOut) {
  const float u     = f.x; // [-1..1] across frond width
  const float t     = clamp(f.y, 0.0, 1.0);
  const float close = f.z;
  const float seed  = f.w / 15.0;

  // Stem near base.
  if(t < 0.12) {
    if(abs(u) > 0.16)
      return false;
    colOut     = mix(groundCol, vec3(0.10, 0.15, 0.06), 0.65);
    roughOut   = 0.78;
    throughOut = 0.35;
    return true;
    }

  const float au   = abs(u);
  // Central rachis stem always solid along spine.
  const bool  spine = au < 0.075 * (1.0 - 0.55 * t);

  // 8 paired serrated leaflets (pinnae) angled slightly forward along the frond.
  const float leafCoord = (t - 0.12) * 9.5 - au * 0.68;
  const float leafFrac  = fract(leafCoord);
  const float leaflet   = sin(leafFrac * 3.14159265);
  // Outer frond silhouette tapers to a point at tip and base.
  const float env       = smoothstep(0.0, 0.12, t) * (1.0 - smoothstep(0.68, 1.0, t));
  const float reach     = mix(0.95, 0.30 + 0.70 * pow(max(leaflet, 0.0), 0.55), close) * (0.28 + 0.72 * env);

  if(!spine && au > reach)
    return false;

  // Sub-serration veining along each leaflet.
  const float subVein = 0.90 + 0.10 * sin(au * 22.0 + leafFrac * 6.28318);
  const vec3  deepFern  = mix(vec3(0.07, 0.15, 0.05), vec3(0.09, 0.17, 0.06), seed);
  const vec3  sunFern   = mix(vec3(0.18, 0.30, 0.09), vec3(0.24, 0.34, 0.11), seed);
  vec3 baseCol = mix(deepFern, sunFern, smoothstep(0.12, 0.92, t) * 0.75 + au * 0.25);
  // Blend subtly with local ground color so ferns anchor naturally into forest/swamp lighting.
  baseCol = mix(baseCol, baseCol * (0.65 + 0.70 * groundCol / max(max(groundCol.r, max(groundCol.g, groundCol.b)), 0.15)), 0.35);
  if(spine)
    baseCol *= 0.74;

  colOut     = baseCol * subVein;
  roughOut   = 0.64;
  throughOut = spine ? 0.35 : 0.70;
  return true;
  }

// Procedural SDF for tall swamp/marsh cattails (inEar: x=u[-1..1], y=t[0..1], z=close[0..1], w=seed).
bool grassCattailCard(vec4 f, vec3 groundCol, out vec3 colOut, out float roughOut, out float throughOut) {
  const float au   = abs(f.x);
  const float t    = clamp(f.y, 0.0, 1.0);
  const float seed = f.w / 15.0;

  if(t < GrassCattailHeadFrom) {
    // Slender reed stalk.
    if(au > 0.38)
      return false;
    const float cyl = sqrt(max(1.0 - (au / 0.38) * (au / 0.38), 0.05));
    colOut     = mix(groundCol * vec3(0.55, 0.78, 0.45), vec3(0.22, 0.29, 0.11), 0.45 + 0.35 * t) * (0.78 + 0.22 * cyl);
    roughOut   = 0.66;
    throughOut = 0.50;
    return true;
    }

  if(t <= GrassCattailHeadTo) {
    // Velvety dark brown cylindrical cattail head with rounded capsule ends.
    const float ht  = (t - GrassCattailHeadFrom) / (GrassCattailHeadTo - GrassCattailHeadFrom);
    const float cap = smoothstep(0.0, 0.14, ht) * (1.0 - smoothstep(0.86, 1.0, ht));
    const float hw  = 0.22 + 0.76 * sqrt(max(cap, 0.0));
    if(au > hw)
      return false;
    const float cyl  = sqrt(max(1.0 - (au / max(hw, 0.05)) * (au / max(hw, 0.05)), 0.08));
    const float fuzz = 0.90 + 0.10 * sin(ht * 95.0 + au * 19.0 + seed * 12.0);
    const vec3  head = mix(vec3(0.11, 0.055, 0.025), vec3(0.17, 0.09, 0.042), seed);
    colOut     = head * (0.70 + 0.42 * cyl) * fuzz;
    roughOut   = 0.95; // matte velvety seedhead
    throughOut = 0.12;
    return true;
    }

  // Thin pale-straw apical spike above the brown head.
  const float st = (t - GrassCattailHeadTo) / (1.0 - GrassCattailHeadTo);
  if(au > 0.22 * (1.0 - 0.75 * st))
    return false;
  colOut     = vec3(0.38, 0.34, 0.18) * (0.85 + 0.15 * (1.0 - st));
  roughOut   = 0.80;
  throughOut = 0.40;
  return true;
  }
#endif

#endif
