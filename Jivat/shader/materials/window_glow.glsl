#ifndef WINDOW_GLOW_GLSL
#define WINDOW_GLOW_GLSL

// Windows that glow at night (reports/render-features/2026-11-15-night-interiors): a material with `emissive` and
// `window` in materials.json (BK_WINDOW). The ORM's alpha marks what glows; every repeat of the texture is one
// window with its own evening. The numbers are those of common/graphics/windowglow.h: keep them in step.

const float WindowOnFrom    = 21.25;
const float WindowOnSpread  = 1.0;
const float WindowOffSpread = 2.0;
const float WindowFade      = 0.2;
const float WindowDawn      = 28.75;
const float WindowMinUntil  = 18.0;
const float WindowMaxUntil  = 36.0;
const float WindowDimmest   = 0.55;
// A window's numbers drift from wall to wall over this many cm, so that two walls with the same repeats differ
const float WindowWallCell  = 700.0;
// The windows of a house fade over this long before its bedtime, as its lamps go out one after another
// (HouseLights::SnuffSpread, common/graphics/houselights.h)
const float HouseSnuffSpread = 0.15;

float windowPackedLit(uint bits) {
  return float(bits & 0xFFu)/255.0;
  }

float windowPackedUntil(uint bits) {
  return WindowMinUntil + float((bits>>8) & 0xFFu)*((WindowMaxUntil-WindowMinUntil)/255.0);
  }

uint windowPackedAutoStyle(uint bits) {
  return (bits >> 16) & 0xFFu;
  }

// Must match WindowAuto::Style in common/graphics/windowauto.h.
const uint WindowAutoShutterStone    = 1u;
const uint WindowAutoShutterFachwerk = 2u;
const uint WindowAutoShutterSingle   = 3u;
const uint WindowAutoLeadedRich      = 4u;
const uint WindowAutoFullLeaded      = 5u;
const uint WindowAutoMonasteryLancet = 6u;
const uint WindowAutoMonasteryRound  = 7u;
const uint WindowAutoShipCabins      = 8u;
const uint WindowAutoCellarSquare    = 9u;
const uint WindowAutoCellarDiamond   = 10u;
const uint WindowAutoBoardedSlits    = 11u;
const uint WindowAutoOldCampOpening  = 12u;

float windowBoxMask(vec2 f, vec2 lo, vec2 hi, float feather) {
  const vec2 a = smoothstep(lo - feather, lo + feather, f);
  const vec2 b = 1.0 - smoothstep(hi - feather, hi + feather, f);
  return a.x * a.y * b.x * b.y;
  }

// Procedural pane/slit mask for automatic night windows without manual ORM alpha masks.
float windowAutoMask(uint style, vec2 uv, vec3 albedo) {
  const vec2  f     = fract(uv);
  const float luma  = dot(albedo, vec3(0.299, 0.587, 0.114));
  const float maxCh = max(albedo.r, max(albedo.g, albedo.b));

  if(style == WindowAutoShutterStone) {
    // NW_CITY_WINDOW_01: stone wall + closed double wooden shutters (u: 0.38..0.67, v: 0.20..0.55, split 0.525)
    const float box   = windowBoxMask(f, vec2(0.375, 0.195), vec2(0.675, 0.555), 0.008);
    const float mid   = (1.0 - smoothstep(0.004, 0.017, abs(f.x - 0.525))) * windowBoxMask(f, vec2(0.49, 0.205), vec2(0.56, 0.545), 0.006);
    const float edgeL = (1.0 - smoothstep(0.003, 0.014, abs(f.x - 0.383))) * box;
    const float edgeR = (1.0 - smoothstep(0.003, 0.014, abs(f.x - 0.667))) * box;
    const float edgeT = (1.0 - smoothstep(0.003, 0.014, abs(f.y - 0.205))) * box;
    const float edgeB = (1.0 - smoothstep(0.003, 0.014, abs(f.y - 0.545))) * box;
    const float slit  = max(mid, 0.72 * max(max(edgeL, edgeR), max(edgeT, edgeB)));
    return slit * mix(0.75, 1.0, smoothstep(0.20, 0.55, f.y));
    }
  if(style == WindowAutoShutterFachwerk) {
    // NW_CITY_WINDOW_02/03: fachwerk + closed double shutters (u: 0.23..0.75, v: 0.17..0.63, split 0.485)
    const float box   = windowBoxMask(f, vec2(0.225, 0.165), vec2(0.755, 0.635), 0.008);
    const float mid   = (1.0 - smoothstep(0.004, 0.016, abs(f.x - 0.485))) * windowBoxMask(f, vec2(0.45, 0.175), vec2(0.52, 0.625), 0.006);
    const float edgeL = (1.0 - smoothstep(0.003, 0.013, abs(f.x - 0.233))) * box;
    const float edgeR = (1.0 - smoothstep(0.003, 0.013, abs(f.x - 0.747))) * box;
    const float edgeT = (1.0 - smoothstep(0.003, 0.013, abs(f.y - 0.175))) * box;
    const float edgeB = (1.0 - smoothstep(0.003, 0.013, abs(f.y - 0.625))) * box;
    const float slit  = max(mid, 0.70 * max(max(edgeL, edgeR), max(edgeT, edgeB)));
    return slit * mix(0.75, 1.0, smoothstep(0.17, 0.63, f.y));
    }
  if(style == WindowAutoShutterSingle) {
    // NW_CITY_STONEWALL_WINDOW_01: stone wall + single wooden shutter (u: 0.405..0.58, v: 0.32..0.61)
    const float box   = windowBoxMask(f, vec2(0.400, 0.315), vec2(0.585, 0.615), 0.008);
    const float edgeL = (1.0 - smoothstep(0.003, 0.014, abs(f.x - 0.408))) * box;
    const float edgeR = (1.0 - smoothstep(0.003, 0.014, abs(f.x - 0.577))) * box;
    const float edgeT = (1.0 - smoothstep(0.003, 0.014, abs(f.y - 0.323))) * box;
    const float edgeB = (1.0 - smoothstep(0.003, 0.014, abs(f.y - 0.607))) * box;
    return 0.85 * max(max(edgeL, edgeR), max(edgeT, edgeB));
    }
  if(style == WindowAutoLeadedRich) {
    // NW_CITY_RICH_WINDOW_01: upper-quarter leaded glass pane (u: 0.355..0.635, v: 0.215..0.610), dark lead grid stays dark
    const float pane = windowBoxMask(f, vec2(0.360, 0.220), vec2(0.630, 0.605), 0.008);
    if(pane <= 0.0)
      return 0.0;
    const float glass = smoothstep(0.04, 0.17, luma);
    const float grad  = mix(0.68, 1.0, smoothstep(0.22, 0.60, f.y));
    return pane * glass * grad;
    }
  if(style == WindowAutoFullLeaded) {
    // OBJ_CITY_WINDOWSTONE_01, NW_MONASTERY_WINDOW_09: full-UV leaded/frosted glass
    const float glass = smoothstep(0.04, 0.16, luma);
    const float edge  = windowBoxMask(f, vec2(0.03, 0.03), vec2(0.97, 0.97), 0.02);
    const float grad  = mix(0.72, 1.0, smoothstep(0.10, 0.85, f.y));
    return glass * edge * grad;
    }
  if(style == WindowAutoMonasteryLancet) {
    // NW_MONASTERY_WINDOW_01/10: tall stained-glass Gothic lancet; dark background & lead tracery masked out
    const float box   = windowBoxMask(f, vec2(0.405, 0.02), vec2(0.555, 0.985), 0.01);
    const float glass = smoothstep(0.06, 0.20, maxCh);
    return box * glass * mix(0.78, 1.0, smoothstep(0.05, 0.85, f.y));
    }
  if(style == WindowAutoMonasteryRound) {
    // NW_MONASTERY_WINDOW_06/11: round & rose stained-glass monastery window
    const float r = length(f - vec2(0.5));
    const float circle = 1.0 - smoothstep(0.355, 0.395, r);
    if(circle <= 0.0)
      return 0.0;
    // Separate stained/frosted glass from dark stone tracery
    const float glass = smoothstep(0.18, 0.42, maxCh);
    return circle * glass;
    }
  if(style == WindowAutoShipCabins) {
    // NW_SHIP_WALLWINDOWS_01: 4 paladin ship cabin windows along upper hull (v: 0.19..0.285), iron grates stay dark
    const float bandV = smoothstep(0.185, 0.198, f.y) * (1.0 - smoothstep(0.275, 0.290, f.y));
    if(bandV <= 0.0)
      return 0.0;
    const float cellU = fract(f.x * 4.0);
    const float bandU = smoothstep(0.26, 0.31, cellU) * (1.0 - smoothstep(0.69, 0.74, cellU));
    const float glass = smoothstep(0.05, 0.17, maxCh);
    return bandV * bandU * glass;
    }
  if(style == WindowAutoCellarSquare) {
    // NW_CITY_FACHWERKBASEMENT_WINDOW_01: small dark square basement opening
    const float box = windowBoxMask(f, vec2(0.415, 0.360), vec2(0.525, 0.475), 0.012);
    return box * (1.0 - smoothstep(0.12, 0.26, luma)) * 0.85;
    }
  if(style == WindowAutoCellarDiamond) {
    // NW_CITY_WINDOW_SMALL_01: diagonal diamond cellar opening around (0.51, 0.37)
    const float d = abs(f.x - 0.51) + abs(f.y - 0.37);
    const float open = 1.0 - smoothstep(0.125, 0.155, d);
    return open * (1.0 - smoothstep(0.16, 0.32, luma)) * 0.80;
    }
  if(style == WindowAutoBoardedSlits) {
    // NW_CITY_WINDOW_SMALL_02: boarded cellar planks — glow ONLY through dark gaps between boards
    const float box = windowBoxMask(f, vec2(0.34, 0.21), vec2(0.69, 0.53), 0.01);
    return box * (1.0 - smoothstep(0.05, 0.13, maxCh));
    }
  if(style == WindowAutoOldCampOpening) {
    // OW_OLDCAMP_WINDOW_01..03, OCODWATORFENSTER: dark interior opening inside central stone frame
    const float box = windowBoxMask(f, vec2(0.38, 0.17), vec2(0.66, 0.78), 0.01);
    return box * (1.0 - smoothstep(0.03, 0.10, maxCh)) * mix(0.72, 1.0, smoothstep(0.20, 0.75, f.y));
    }
  return 0.0;
  }

uint windowHash(uint x) {
  x ^= x >> 15; x *= 0x2C1B3C6Du;
  x ^= x >> 12; x *= 0x297A2D39u;
  x ^= x >> 15;
  return x;
  }

vec3 windowHash3(ivec3 p) {
  const uint h = windowHash(uint(p.x)*0x9E3779B1u ^ windowHash(uint(p.y)*0x85EBCA77u ^ windowHash(uint(p.z)*0xC2B2AE3Du + 0x27D4EB2Fu)));
  return vec3(float(h & 0x3FFu), float((h>>10) & 0x3FFu), float((h>>20) & 0x3FFu))/1024.0;
  }

// smooth over the lattice: a small error of the place moves the numbers a little, never to another window's
vec3 windowWallNoise(vec3 p) {
  const ivec3 i = ivec3(floor(p));
  vec3  f = fract(p);
  f = f*f*(3.0-2.0*f);
  const vec3 a = mix(mix(windowHash3(i+ivec3(0,0,0)), windowHash3(i+ivec3(1,0,0)), f.x),
                     mix(windowHash3(i+ivec3(0,1,0)), windowHash3(i+ivec3(1,1,0)), f.x), f.y);
  const vec3 b = mix(mix(windowHash3(i+ivec3(0,0,1)), windowHash3(i+ivec3(1,0,1)), f.x),
                     mix(windowHash3(i+ivec3(0,1,1)), windowHash3(i+ivec3(1,1,1)), f.x), f.y);
  return mix(a, b, f.z);
  }

// What is left of the light of a window at this place by the evening hour e, 0..1: a window on a wall of a house
// of the scene block goes out with the house's lamps (HouseLights::windowShare), so a lit window means a lamp
// burns inside; a window of no house keeps its own evening. Only where main.frag's scene block is in scope
float windowHouse(vec3 centre, float e) {
  for(uint i=0u; i<scene.houseCount; ++i) {
    const vec4 at   = scene.house[i*3u];
    const vec4 size = scene.house[i*3u + 1u];
    const vec3 d    = centre - at.xyz;
    const vec3 l    = vec3(d.x*at.w + d.z*size.w, d.y, d.z*at.w - d.x*size.w);
    if(any(greaterThan(abs(l), size.xyz)))
      continue;
    const float bed = scene.house[i*3u + 2u].x;
    return 1.0 - smoothstep(bed - HouseSnuffSpread, bed, e);
    }
  return 1.0;
  }

// The light of the window a pixel belongs to, 0..1 (WindowGlow::light with a slow flicker of the candle behind it).
// uv: of the mesh, a repeat is a window; pos: the pixel in the world, cm; the derivatives are a pixel's steps of both;
// dayHour: 0..24; tick: ms
float windowLight(uint bits, vec2 uv, vec3 pos, vec2 duvdx, vec2 duvdy, vec3 dpdx, vec3 dpdy, float dayHour, uint tick) {
  // by day no window burns: nothing below is worth its cost
  const float e = dayHour<12.0 ? dayHour+24.0 : dayHour;
  if(e<WindowOnFrom || e>WindowDawn+WindowFade)
    return 0.0;
  // the middle of the repeat in the world: pos is linear in uv over a flat wall
  const vec2  f   = fract(uv) - vec2(0.5);
  const float det = duvdx.x*duvdy.y - duvdx.y*duvdy.x;
  vec3 centre = pos;
  if(abs(det)>1e-12) {
    const vec3 dpdu = (dpdx*duvdy.y - dpdy*duvdx.y)/det;
    const vec3 dpdv = (dpdy*duvdx.x - dpdx*duvdy.x)/det;
    centre = pos - dpdu*f.x - dpdv*f.y;
    }
  const ivec2 tile = ivec2(floor(uv));
  const vec3  r    = fract(windowHash3(ivec3(tile, 7)) + windowWallNoise(centre/WindowWallCell));

  const float lit = windowPackedLit(bits), until = windowPackedUntil(bits);
  if(r.x>=lit)
    return 0.0;
  const float on = WindowOnFrom + r.y*WindowOnSpread;
  float off = until + (r.z-0.5)*WindowOffSpread;
  if(until>=WindowDawn)
    off = WindowDawn - r.z*0.5;
  off = clamp(off, on+0.5, WindowDawn);
  float s = smoothstep(on, on+WindowFade, e)*(1.0 - smoothstep(off, off+WindowFade, e));
  if(s<=0.0)
    return 0.0;
  s *= windowHouse(centre, e);
  if(s<=0.0)
    return 0.0;
  // a candle behind a window: a slow sway of a tenth, each window in its own time; the clock wraps at 20 pi s
  const float t = float(tick % 62832u)*0.001;
  const float flicker = 1.0 - 0.06*(1.0 + sin(t*2.3 + r.y*40.0)) - 0.03*(1.0 + sin(t*5.9 + r.z*40.0));
  return s*mix(WindowDimmest, 1.0, fract(r.y*7.31 + r.z*3.17))*flicker;
  }

#endif
