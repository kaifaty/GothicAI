#ifndef VSM_COMMON_GLSL
#define VSM_COMMON_GLSL

#extension GL_EXT_samplerless_texture_functions : enable

#define VSM_ENABLE_SUN  1
#define VSM_ENABLE_OMNI 1

const int VSM_PAGE_SIZE     = 128;
const int VSM_PAGE_TBL_SIZE = 32;  // small for testing, 64 can be better
const int VSM_PAGE_MIPS     = 16;
const int VSM_CROWN_DIRTY   = 1 << 30; // cacheTags.z, outside the physical slot index
const int VSM_CROWN_TURN    = 1 << 29; // the same, but the page may be shown as it is for some frames more
const int VSM_CROWN_LATE    = 1 << 28; // the same, until the page's own turn (vsmPageTurn)
const int VSM_CROWN_FLAGS   = VSM_CROWN_DIRTY | VSM_CROWN_TURN | VSM_CROWN_LATE;
const uint VSM_LATE_TURNS   = 16u;     // frames a late page may wait. VsmCache::LateTurns
const float VSM_DEPTH_STEPS = 256.0;   // the sun's depth range snaps by 1/256 of itself. VsmSunGrid::DepthSnapCm
const uint VsmSkinnedCrown = 1u << 14u;
const uint VsmRestedCrown  = 1u << 15u;
const uint VsmDistantCrown = 1u << 24u; // GpuInstance.flags, after the sector bits (16..23)
// The static pages of the finest mips refreshed in one frame, halved after each frame that did not fit
const int  VSM_NEAR_MIPS   = 2;
const uint VSM_NEAR_PAGES  = 256u;
const uint VSM_NEAR_SHIFTS = 5u;
const int  VSM_NEAR_TURNS  = 16; // frames to refresh every near page around a moving camera, VsmCache::NearTurns
const uint VsmCrownTexels  = 21u;       // push.flags of cullVsm, two bits: log2 of the sun texels a crown's cut may be off by
const uint VsmNearCrowns   = 1u << 20u; // push.flags of cullVsm: crowns at rest are cached at mips 0 and 1 too
// Receiver depth is written with its low 16 bits clear. On the fog caster mips the low bit is
// set for fog-only marks and remains clear where the GBuffer marked a receiver before fog.
const uint VSM_FOG_ONLY_DEPTH_BIT = 1u;
bool vsmFogCasterMip(uint mip) {
  return 4u<=mip && mip<=6u;
  }

//const int VSM_FOG_MIP       = 6;
//const int VSM_PAGE_PER_ROW  = 4096/VSM_PAGE_SIZE;
const int VSM_FOG_MIP       = 5;
const int VSM_PAGE_PER_ROW  = 8192/VSM_PAGE_SIZE;
const int VSM_MAX_PAGES     = VSM_PAGE_PER_ROW * VSM_PAGE_PER_ROW; // 4096
const int VSM_CLIPMAP_SIZE  = VSM_PAGE_SIZE * VSM_PAGE_TBL_SIZE;
// Shared 8192x8192 staticPageData atlas layout (VsmCache, common/graphics/vsmcache.h):
//   rows  0..31 (2048 tiles): sun static pages (1x1)
//   rows 32..51 (1280 tiles): 80 omni 4x4 face slots [0..79]
//   rows 52..57 ( 384 tiles): 96 omni 2x2 face slots [80..175]
//   rows 58..63 ( 384 tiles): 384 omni 1x1 face slots [176..559]
const uint VSM_MAX_SUN_STATIC_PAGES = 32u * uint(VSM_PAGE_PER_ROW); // 2048
const uint VSM_OMNI_SLOTS_4         = 80u;
const uint VSM_OMNI_SLOTS_2         = 96u;
const uint VSM_OMNI_SLOTS_1         = 384u;
const uint VSM_OMNI_TOTAL_SLOTS     = VSM_OMNI_SLOTS_4 + VSM_OMNI_SLOTS_2 + VSM_OMNI_SLOTS_1; // 560
const uint VSM_PAGE_WORDS           = uint((VSM_MAX_PAGES + 31) / 32); // 128
const uint VSM_TILE_UNCACHED        = 0xFFFFFFFEu;
const uint VSM_TILE_UNUSED          = 0xFFFFFFFFu;
// Meshlet-page pairs the shadow pages may draw a frame (peak 18.6k at 1280x720 on Ryzen, 2026-11-04); the buffers of
// pairs and of candidates are sized to it (DrawCommands::VsmMaxMeshlets; JIVAT_VSM_PAIRS sets another cap for a
// study, DrawCommands::vsmPairCap). The visibility pass lists a cluster for each page entry its sphere touches; the
// meshlets' pass (vsm_cull_meshlets.comp) keeps an object's meshlets whose own spheres touch the entry. The pairs go by
// bins: when the frame asks more than the cap, the last bins in their order are left out whole, the same ones in every
// frame (vsm_cull_meshlets.comp) - reports/engine/2026-11-16-modern-trees/shadow-flicker.md, «Второй круг»
const uint VSM_MAX_MESHLETS = 512u*1024u;
// A slot the meshlets' pass reserved and found no meshlet for (it never should): the packing skips it, so the slot does
// not keep an older frame's pair (vsm_cull_meshlets.comp, vsm_pack_draws.comp)
const uint VSM_PAIR_SKIP = 0xFFFFFFFFu;
// The bins of pairs in the order they are drawn when the pairs are short: the lamps' faces by the lamp's distance from
// the camera, then the sun's pages by mip from the finest and in a mip by the ring of the page table, from the centre
// out. A ring is VSM_RING_WIDTH pages wide, so a mip uses VSM_RING_BINS/VSM_RING_WIDTH of its bins
const int  VSM_LAMP_BINS = 16;
const int  VSM_RING_BINS = VSM_PAGE_TBL_SIZE/2;
// The layout of the sun's entries (vsm_clump_pages.comp, vsm_merge_pages.comp) is a function of the marked pages on the
// grid of the page table alone: quads of 2x2 pages at even x and y, stripes of them that end at the next ring and at
// each VSM_STRIPE_PAGES-th column. The table's centre is even, so a quad of the grid and a stripe lie in one ring of
// VSM_RING_WIDTH pages, and an entry's bin is the bin of each of its pages, whatever else is marked and whatever bins
// the frame before drew. Before, quads took the grid from the first marked page of a stripe of rows and stripes ran
// across rings: a page's bin followed the marks of TAA's jittered frame, and, split by the cut, the demand followed the
// cut (reports/engine/2026-11-16-modern-trees/shadow-flicker.md, «Третий круг»)
const int  VSM_RING_WIDTH   = 2;
const int  VSM_STRIPE_PAGES = 8;
const int  VSM_PAIR_BINS = VSM_LAMP_BINS + VSM_PAGE_MIPS*VSM_RING_BINS;
const int  VSM_BIN_WORDS = (VSM_PAIR_BINS+31)/32;
// Geometry statistics order: other, visual spruce GLB and coarse spruce GLB, for each sun mip then for all lamps.
// In the diagnostic cull/pack variants only, the high bits of the intermediate entry carry ShadowCluster.commandId's
// class (bits 16–17) and whether the probe selects a different GLB (bit 18). The raster payload carries just the entry.
const uint VSM_GEOMETRY_CLASSES = 3u;
const uint VSM_GEOMETRY_ROWS    = VSM_GEOMETRY_CLASSES*(VSM_PAGE_MIPS+1);
const uint VSM_GEOMETRY_MASK    = 0x70000u;
const uint VSM_GEOMETRY_PROBE   = 0x40000u;
const uint VSM_GEOMETRY_COARSE  = 0x20000u;
// No sphere of an object's meshlets (Bucket::meshletSpheres): its cluster is taken whole
const uint VSM_NO_SPHERES = 0xFFFFFFFFu;
// In the candidate's SunCaster word, the top bit selects L1 and the low bits hold the instance word offset.
const uint VSM_SUN_LOD1 = 1u << 31;
#define VSM_SUN_MASKED_L4 (1u << 30)
#define VSM_SUN_COARSE_SIDE (1u << 31) // in SunCaster::meshletCount
// const int VSM_CUBE_TBL_SIZE = 2;

struct VsmHeader {
  uint  pageCount;
  uint  meshletCount;
  uint  counterM;
  uint  counterV;
  uint  pagePerMip[VSM_PAGE_MIPS];
  ivec4 pageBbox[VSM_PAGE_MIPS];
  uint  pageOmniCount;
  // statistics for JIVAT_VSM_STATS (Renderer::vsmStats), filled every frame
  uint  pageListCount;     // entries listed for the allocator: sun pages and light faces
  uint  pagePlaced;        // entries the allocator placed in the pool
  uint  omniTileOverflow;  // 16x16 screen tiles with more shadowed lights than a tile holds
  uint  omniTileLightsMax; // most shadowed lights in one tile
  uint  pairSpill;         // pairs the packing put past their draw's range (vsm_pack_draws.comp): 0 unless broken
  uint  candidateCount;    // cluster-entry candidates of the visibility pass; past the cap of pairs they are lost
  uint  clusterPairs;      // pairs the candidates' clusters ask whole: the demand before the meshlets' test
  uint  admitBits[VSM_BIN_WORDS];     // the bins drawn this frame, a bit each (vsm_cull_meshlets.comp)...
  uint  admitPrevBits[VSM_BIN_WORDS]; // ...and the frame before: vsm_clear.comp moves the one into the other
  uint  pairDemand[VSM_PAIR_BINS];    // pairs of each bin after the meshlets' test
  uint  uncachedOmniCount;            // omni entries not backed by staticPageData this frame (volatile/overflow/off)
  uint  uncachedSunCount;             // sun entries not backed by staticPageData this frame (overflow)
  uint  cachedBits[VSM_PAGE_WORDS];   // bit[entry] = 1 when vsm.pageList[entry] is backed by staticPageData
  uint  dynEntryBits[VSM_PAGE_WORDS]; // bit[entry] = 1 when DynamicOverlay emitted >= 1 meshlet to entry
  };

uint vsmOmniSlotSize(uint slot) {
  if(slot < VSM_OMNI_SLOTS_4)
    return 4u;
  if(slot < VSM_OMNI_SLOTS_4 + VSM_OMNI_SLOTS_2)
    return 2u;
  return 1u;
  }

ivec2 vsmOmniSlotTile(uint slot) {
  if(slot < VSM_OMNI_SLOTS_4)
    return ivec2(int((slot % 16u) * 4u), int(32u + (slot / 16u) * 4u));
  if(slot < VSM_OMNI_SLOTS_4 + VSM_OMNI_SLOTS_2) {
    const uint i = slot - VSM_OMNI_SLOTS_4;
    return ivec2(int((i % 32u) * 2u), int(52u + (i / 32u) * 2u));
    }
  const uint i = slot - (VSM_OMNI_SLOTS_4 + VSM_OMNI_SLOTS_2);
  return ivec2(int(i % 64u), int(58u + (i / 64u)));
  }

uint vsmOmniSlotPhysBase(uint slot) {
  const ivec2 t = vsmOmniSlotTile(slot);
  return uint(t.y * VSM_PAGE_PER_ROW + t.x);
  }

// The final word of a packed meshlet's 8-bit index list encodes both counts when its first two indices are equal.
uvec2 vsmMeshletCounts(uint lastIndexWord, uint maxVertices, uint maxPrimitives) {
  if(bitfieldExtract(lastIndexWord, 0, 8)==bitfieldExtract(lastIndexWord, 8, 8))
    return uvec2(bitfieldExtract(lastIndexWord, 24, 8), bitfieldExtract(lastIndexWord, 16, 8));
  return uvec2(maxVertices, maxPrimitives);
  }

// A lamp's bin by its distance from the camera, cm: under 2.56 m the first, each next twice as far
uint vsmLampBin(float dist) {
  return uint(clamp(findMSB(uint(dist/256.0))+1, 0, VSM_LAMP_BINS-1));
  }

// A sun's entry's bin: its mip, then the ring of the mip's page table its farthest page is in, from the centre out;
// an entry holds one ring (VSM_RING_WIDTH)
uint vsmSunBin(const ivec3 page, const ivec2 sz) {
  const int c  = VSM_PAGE_TBL_SIZE/2;
  const int rx = max(page.x+sz.x-1-c, c-1-page.x);
  const int ry = max(page.y+sz.y-1-c, c-1-page.y);
  return uint(VSM_LAMP_BINS + page.z*VSM_RING_BINS + clamp(max(rx, ry)/VSM_RING_WIDTH, 0, VSM_RING_BINS-1));
  }

uint packVsmPageInfo(ivec3 at, ivec2 size) {
  // 1 : 8 : 8 : 7 : 4 : 4
  return ((at.x & 0xFF) << 1) | ((at.y & 0xFF) << 9) | ((at.z & 0x7F) << 17) | ((size.x & 0xF) << 24) | ((size.y & 0xF) << 28);
  }

ivec3 unpackVsmPageInfo(uint p) {
  ivec3 r;
  r.x = int(p >>  1) & 0xFF;
  r.y = int(p >>  9) & 0xFF;
  r.z = int(p >> 17) & 0x7F;
  return r;
  }

ivec2 unpackVsmPageSize(uint p) {
  ivec2 r;
  r.x = int(p >> 24) & 0xF;
  r.y = int(p >> 28) & 0xF;
  return r;
  }

uint packVsmPageInfo(uint lightId, uint face, ivec2 at, ivec2 size) {
  // 1 : 15 : 4 : 4 : 4 : 4
  // uint idx = lightId*6 + face; // 5k omni lights
  // return 0x1 | ((idx & 0x7FFF) << 1) | ((at.x & 0xF) << 16) | ((at.y & 0xF) << 20) | ((size.x & 0xF) << 24) | ((size.y & 0xF) << 28);
  uint idx = lightId*6 + face; // 1398k omni lights
  return 0x1 | ((idx & 0x7FFFFF) << 1) | ((size.x & 0xF) << 24) | ((size.y & 0xF) << 28);
  }

bool vsmPageIsOmni(uint p) {
  return (p & 0x1)==0x1;
  }

uvec2 unpackLightId(uint p) {
  uint i = uint(p >> 1) & 0x7FFFFF;
  return uvec2(i/6, i%6);
  }

ivec2 unpackVsmPageInfoProj(uint p) {
  return ivec2(0);
  // ivec2 r;
  // r.x = int(p >> 16) & 0xF;
  // r.y = int(p >> 20) & 0xF;
  // return r;
  }

uint packVsmPageId(uint pageI) {
  return pageI;
  }

uint packVsmPageId(ivec2 at) {
  return (at.x + at.y*VSM_PAGE_PER_ROW);
  }

ivec2 unpackVsmPageId(uint pageId) {
  return ivec2(pageId%VSM_PAGE_PER_ROW, pageId/VSM_PAGE_PER_ROW);
  }

bool vsmPageClip(ivec2 fragCoord, const uint page) {
  ivec4 pg = ivec4(unpackVsmPageId(page) * VSM_PAGE_SIZE, 0, 0);
  pg.zw = pg.xy + ivec2(VSM_PAGE_SIZE);

  ivec2 f = fragCoord;
  if(pg.x <= f.x && f.x<pg.z &&
     pg.y <= f.y && f.y<pg.w)
    return true;
  return false;
  }

int vsmCalcMipIndex(in vec2 shPos) {
#if 1
  float d  = max(abs(shPos.x), abs(shPos.y));
  uint  id = uint(d);
  return findMSB(id)+1;
#else
  float x = ceil(log2(max(abs(shPos.x), 1)));
  float y = ceil(log2(max(abs(shPos.y), 1)));
  return int(max(x,y));
#endif
  }

int vsmCalcMipIndex(in vec2 shPos, int minMip) {
  return max(vsmCalcMipIndex(shPos), minMip);
  }

// Fractional page offset in [-0.5, +0.5) that locks mip's virtual page table to the world page grid
// (mirrored in VsmSunGrid::mipPageBias). Zero for mip 0 and when pageOrigin is (0, 0).
vec2 vsmMipPageBias(int mip, ivec2 pageOrigin) {
  if(mip<=0 || mip>=VSM_PAGE_MIPS)
    return vec2(0.0);
  const int   mask     = (1 << mip) - 1;
  const int   halfSpan = 1 << (mip - 1);
  const ivec2 rem      = ((pageOrigin + halfSpan) & mask) - halfSpan;
  return vec2(rem) / float(1 << mip);
  }

// Integer world-page index at the centre of mip's virtual page table (table cell 16),
// mirrored in VsmSunGrid::mipWorldOrigin.
ivec2 vsmMipWorldOrigin(int mip, ivec2 pageOrigin) {
  if(mip<=0 || mip>=VSM_PAGE_MIPS)
    return pageOrigin;
  const int   mask     = (1 << mip) - 1;
  const int   halfSpan = 1 << (mip - 1);
  const ivec2 rem      = ((pageOrigin + halfSpan) & mask) - halfSpan;
  return (pageOrigin - rem) >> mip;
  }

vec2 vsmSunPagePos(vec2 shPos, int mip, ivec2 pageOrigin) {
  return (shPos/float(1 << mip)*0.5 + 0.5)*float(VSM_PAGE_TBL_SIZE) + vsmMipPageBias(mip, pageOrigin);
  }

int vsmCalcMipIndexAligned(vec2 shPos, int minMip, ivec2 pageOrigin) {
  int mip = vsmCalcMipIndex(shPos, minMip);
  if(mip<VSM_PAGE_MIPS) {
    const vec2 p = vsmSunPagePos(shPos, mip, pageOrigin);
    if(any(lessThan(p, vec2(0.0))) || any(greaterThanEqual(p, vec2(VSM_PAGE_TBL_SIZE))))
      mip++;
    }
  return mip;
  }

int vsmCalcMipIndexFog(in vec2 shPos) {
  float d  = max(abs(shPos.x), abs(shPos.y));
  uint  id = uint(d * 16.0);
  return clamp(findMSB(id)+1, VSM_FOG_MIP, VSM_FOG_MIP+4);
  }

uint pageIdHash7(ivec3 src) {
  uint x = (src.x & 0x3) << 0;
  uint y = (src.y & 0x3) << 2;
  uint z = (src.z & 0x7) << 4;
  return x | y | z; // 7bit
  }

float vsmTexelFetch(in utexture2D pageData, const ivec2 pixel) {
  return uintBitsToFloat(texelFetch(pageData, pixel, 0).x);
  }

float vsmTexelFetch(in texture2D pageData, const ivec2 pixel) {
  return texelFetch(pageData, pixel, 0).x;
  }

uint shadowPageIdFetchPage(in vec2 pagePos, in int mip, in utexture3D pageTbl) {
  const ivec2 pageI = ivec2(pagePos);
  const uint  pageD = texelFetch(pageTbl, ivec3(pageI, mip), 0).x;
  if(pageD==0)
    return -1;
  return pageD >> 16u;
  }

float shadowTexelFetchPage(in vec2 pagePos, in int mip, in utexture3D pageTbl, in texture2D pageData) {
  const ivec2 pageI = ivec2(pagePos);
  const vec2  pageF = fract(pagePos);
  const ivec2 at    = ivec2(pageF*VSM_PAGE_SIZE);

  const uint  pageD = texelFetch(pageTbl, ivec3(pageI, mip), 0).x;
  if(pageD==0)
    return -1;

  const uint  pageId      = pageD >> 16u;
  const ivec2 pageImageAt = unpackVsmPageId(pageId)*VSM_PAGE_SIZE + at;
  return vsmTexelFetch(pageData, pageImageAt);
  }

uint shadowPageIdFetch(in vec2 page, in int mip, in utexture3D pageTbl) {
  return shadowPageIdFetchPage((page*0.5+0.5)*VSM_PAGE_TBL_SIZE, mip, pageTbl);
  }

float shadowTexelFetch(in vec2 page, in int mip, in utexture3D pageTbl, in texture2D pageData) {
  return shadowTexelFetchPage((page*0.5+0.5)*VSM_PAGE_TBL_SIZE, mip, pageTbl, pageData);
  }

float shadowTexelFetch_(in vec2 page, in int mip, in utexture3D pageTbl, in texture2D pageData) {
  while(mip >= 0) {
    float s = shadowTexelFetch(page, mip, pageTbl, pageData);
    if(s>=0)
      return s;
    page *= 2.0;
    mip--;
    }
  return 0;
  }

uint vsmLightDirToFace(vec3 d) {
  const vec3 ad = abs(d);
  if(ad.x > ad.y && ad.x > ad.z)
    return d.x>=0 ? 0 : 1;
  if(ad.y > ad.x && ad.y > ad.z)
    return d.y>=0 ? 2 : 3;
  if(ad.z > ad.x && ad.z > ad.y)
    return d.z>=0 ? 4 : 5;
  return 0;
  }

vec3 vsmMapDirToFace(vec3 pos, uint face) {
  // cubemap-face
  switch(face) {
    case 0: pos = vec3(pos.yz, +pos.x); break;
    case 1: pos = vec3(pos.zy, -pos.x); break;
    case 2: pos = vec3(pos.zx, +pos.y); break;
    case 3: pos = vec3(pos.xz, -pos.y); break;
    case 4: pos = vec3(pos.xy, +pos.z); break;
    case 5: pos = vec3(pos.yx, -pos.z); break;
    }
  return pos;
  }

vec2 vsmMapDirToUV(vec3 pos, uint face) {
  // cubemap-face
  pos = vsmMapDirToFace(pos, face);
  return (pos.xy/pos.z)*0.5+0.5;
  }

vec4 vsmApplyProjective(vec3 pos) {
  // projection
  const float zNear = 0.03; //NOTE: 0.05 for bonfire
  const float zFar  = 1.0;
  const float k     = zFar / (zFar - zNear);
  const float kw    = (zNear * zFar) / (zNear - zFar);

  return vec4(pos.xy, pos.z-(pos.z*k+kw), pos.z);
  }

float vsmApplyProjective(float fragZ) {
  const float zNear = 0.03;
  const float zFar  = 1.0;
  const float k     = zFar / (zFar - zNear);
  const float kw    = (zNear * zFar) / (zNear - zFar);

  const float refZ  = (fragZ - (fragZ*k + kw))/fragZ;
  return refZ;
  }

// The turn of a sun page among VSM_LATE_TURNS frames. Neighbours get different turns.
uint vsmPageTurn(ivec2 world) {
  return uint((world.x&1)|((world.y&1)<<1)|((world.x&2)<<1)|((world.y&2)<<2));
  }

#endif
