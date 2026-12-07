#include "grassfield.h"

#include <Tempest/Device>

#include <chrono>
#include <cmath>

#include "graphics/dynamic/frustrum.h"
#include "graphics/grass/grasscull.h"
#include "graphics/sceneglobals.h"
#include "graphics/shaders.h"
#include "resources.h"

using namespace Tempest;

namespace {

using Clock = std::chrono::steady_clock;

constexpr float   SquareCm     = float(Grass::SquareSize/Grass::Unit);
constexpr float   RootsBeyond  = 100.f;    // cm: a root lies no nearer to the camera than its cell less this
constexpr uint32_t WasteEvery  = 30;       // frames between two counts of Grass::Waste

// The fine blades of the short sward (Grass::Params::fine): a ring of their own, cm. All of them to FineFull, a
// share FineFull/d from there, into the ground between FineFade and FineRadius; two links near, one further
constexpr float   FineRadius   = 2000.f;

struct Push final {
  Vec4     origin;
  float    wind         = 1.f;
  float    translucency = 0.f;
  uint32_t table        = 0;     // of the draw's spans in the frame's table (grass.vert)
  uint32_t segments     = 0;
  Vec4     shape;                  // the width at the root and per step, cm; the ring's full and fade, 0 the scene's
  float    swardK       = 0.f;     // repeats of the sward's map in a cm, by the world's x and z; 0 without own layers
  uint32_t pack         = 1;
  uint32_t kind         = 0;     // Grass::KindEar: stalks with an ear (grass_ear.glsl)
  };

uint64_t elapsedNs(Clock::time_point start) {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
  }

}

void GrassField::prepare(uint8_t fId) {
  Stats st;
  st.pack = Grass::packSize();
  st.waiting = last.waiting;
  // the count of the blades submitted for nothing walks every drawn blade: one frame of WasteEvery, kept between
  const bool waste = Grass::wasteOn() && (wasteFrame++ % WasteEvery)==0;
  if(!waste)
    st.waste = last.waste;
  st.drawUs = last.drawUs;
  const bool timeDraw = Grass::wasteOn() && !waste;
  const auto t0 = timeDraw ? Clock::now() : Clock::time_point();
  draws.clear();
  drawIbo = nullptr;
  drawFloraMeshIbo = nullptr;
  drawIndirect = nullptr;
  prepareNs = 0;
  if(!blades || cells.empty()) {
    last = st;
    scene.setGrassDrawn(false);
    return;
    }
  const auto& fr  = scene.frustrum[SceneGlobals::V_Main];
  const bool  squares = !Grass::squaresOff();
  const Vec3  cam     = scene.camPos();

  // A cell is drawn by its squares (reports/engine/2026-11-17-grass-cost): each is tested against the view and has
  // the ranks of its own nearest point, so the blades out of the view and those that by their distance have gone
  // into the ground are not submitted with the rest of the cell. The squares of a ground and a kind go in one draw:
  // its blades are packed in the order of the squares, and the span table maps them to the cell buffer (grass.vert).
  // The links of a blade are the cell's, as before the squares.
  draws.reserve(128);
  spanCpu.clear();
  Grass::PackSpans spans(spanCpu, st.pack);
  for(auto& i:cells) {
    auto& c = i.second;
    if(!c.live || c.count==0)
      continue;
    ++st.cells;
    st.stored += c.count;
    st.bytes  += size_t(c.count)*sizeof(Grass::Blade);
    if(c.dist>ring.radius)
      continue;
    const float pad = float(Grass::CellMargin/Grass::Unit) + c.reach;
    const Vec3 min(float(c.cx)*CellCm-pad,   float(c.minY)/float(Grass::Unit)-10.f, float(c.cz)*CellCm-pad);
    const Vec3 max(float(c.cx+1)*CellCm+pad, float(c.maxY)/float(Grass::Unit)+c.reach, float(c.cz+1)*CellCm+pad);
    const auto cellView = fr.testBbox(min,max);
    if(cellView==Frustrum::T_Invisible)
      continue;

    const uint8_t segments = Grass::broadLinks(c.dist);

    float   dist   = c.dist;
    int32_t tested = -1;
    bool    inView = true;
    struct SqRange final { uint32_t first = 0, count = 0; };
    std::array<std::array<SqRange, Grass::CellSquares*Grass::CellSquares>, Grass::MaxLinkModes> byLink = {};
    std::array<uint8_t, Grass::MaxLinkModes> byLinkN = {};
    uint16_t curSlot = 0;
    uint8_t  curKind = 0;
    bool     hasGroup = false;
    auto flushGroup = [&]() {
      if(!hasGroup)
        return;
      for(uint8_t l = Grass::MaxLinkModes; l>=1; --l) {
        const uint8_t n = byLinkN[l-1];
        if(n==0)
          continue;
        Draw dr;
        dr.cell  = &c;
        dr.slot  = curSlot;
        dr.kind  = curKind;
        dr.links = l;
        dr.table = uint32_t(spanCpu.size());
        spans.reset();
        for(uint8_t k=0; k<n; ++k) {
          const auto& r = byLink[l-1][k];
          spans.add(r.first, r.count);
          dr.count += r.count;
          }
        dr.instances = spans.finish();
        st.instances += dr.instances;
        st.drawn     += dr.count;
        st.fine      += dr.fine() ? dr.count : 0;
        const size_t trisPer = (dr.links == Grass::FloraMeshLod0Link) ? size_t(floraMeshLod0Verts/3u) :
                               (dr.links == Grass::FloraMeshLod1Link) ? size_t(floraMeshLod1Verts/3u) :
                                                                         Grass::packTrisPerBlade(dr.links);
        st.triangles += size_t(dr.count)*trisPer;
        draws.push_back(dr);
        byLinkN[l-1] = 0;
        }
      hasGroup = false;
      };
    const bool allowFlora    = Grass::floraEnabled();
    const bool useFloraMesh  = !Grass::floraMeshOff() && !floraMeshVertsGpu.isEmpty() && !floraMeshIdxGpu.isEmpty();
    const bool useFlora3d    = !Grass::flora3dOff() && floraAlbedo!=nullptr;
    const bool clumpFold     = !Grass::clumpFoldOff();
    const bool tight      = !Grass::tightOff();
    const bool sqLinks    = !Grass::squareLinksOff();
    const float marginCm  = float(Grass::CellMargin/Grass::Unit);
    for(size_t bi=0; bi<c.batches.size(); ++bi) {
      const auto& b    = c.batches[bi];
      if(!allowFlora && Grass::isFloraKind(b.kind))
        continue;
      const bool  fine = b.kind==1;
      if(squares && int32_t(b.square)!=tested) {
        tested = int32_t(b.square);
        const uint8_t sqX = b.square/Grass::CellSquares;
        const uint8_t sqZ = b.square%Grass::CellSquares;
        const float   sx  = float(c.cx)*CellCm + float(sqX)*SquareCm;
        const float   sz  = float(c.cz)*CellCm + float(sqZ)*SquareCm;
        // Exact root bounds for this 2m square: CellMargin only applies on outer cell edges.
        const float rx0 = sx - (sqX==0 ? marginCm : 0.f);
        const float rx1 = sx + SquareCm + (sqX==Grass::CellSquares-1 ? marginCm : 0.f);
        const float rz0 = sz - (sqZ==0 ? marginCm : 0.f);
        const float rz1 = sz + SquareCm + (sqZ==Grass::CellSquares-1 ? marginCm : 0.f);
        const auto& bounds = c.squareBounds[b.square];
        const float ry0 = float(bounds.minY)/float(Grass::Unit);
        const float ry1 = float(bounds.maxY)/float(Grass::Unit);
        if(tight) {
          // every root of the square is in [rx0,rx1]x[ry0,ry1]x[rz0,rz1], so no root is nearer than `dist`. A blade
          // reaches no further from its root than its length, and half its strip across: the widest is a fern's
          // frond (15.5 cm), a far blade is widened by d/full (grassBladeWiden)
          const float dx  = std::max(0.f, std::max(rx0 - cam.x, cam.x - rx1));
          const float dy  = std::max(0.f, std::max(ry0 - cam.y, cam.y - ry1));
          const float dz  = std::max(0.f, std::max(rz0 - cam.z, cam.z - rz1));
          dist   = std::sqrt(dx*dx + dy*dy + dz*dz);
          const float sqReach = std::min(c.reach, float(bounds.maxHeightCm)*2.60f + 18.f + 0.002f*dist);
          inView = dist<=ring.radius && (cellView==Frustrum::T_Full ||
                   fr.testBbox(Vec3(rx0-sqReach, ry0-10.f, rz0-sqReach),
                               Vec3(rx1+sqReach, ry1+sqReach, rz1+sqReach))!=Frustrum::T_Invisible);
          } else {
          const float dx = std::max(0.f, std::max(sx - cam.x, cam.x - (sx+SquareCm)));
          const float dz = std::max(0.f, std::max(sz - cam.z, cam.z - (sz+SquareCm)));
          dist   = std::sqrt(dx*dx + dz*dz);
          inView = dist<=ring.radius && (cellView==Frustrum::T_Full ||
                   fr.testBbox(Vec3(sx-pad,ry0-10.f,sz-pad), Vec3(sx+SquareCm+pad,ry1+c.reach,sz+SquareCm+pad))!=Frustrum::T_Invisible);
          }
        }
      if(!inView || (fine && dist>=FineRadius))
        continue;
      // the ranks and segment LOD at the exact nearest 3D point of this 2m square (grass.vert)
      const float    safeDist = (squares && tight) ? std::max(dist-1.f, 1.f) : std::max(dist-RootsBeyond, 1.f);
      const size_t   rk       = size_t(std::min(256.f, std::ceil(256.f*RankShare*(fine ? FineFull : ring.full)/safeDist)));
      const bool     byLinkSq = squares && sqLinks;
      const float    lodDist  = byLinkSq ? dist : c.dist;
      uint8_t links = 0;
      if(fine) {
        links = uint8_t(lodDist<80.f ? Grass::UltraNearLink : (lodDist<220.f ? 4 : (lodDist<FineFull ? 2 : 1)));
        } else if(useFloraMesh && byLinkSq &&
                  ((b.kind==Grass::KindFlower  && lodDist<950.f) ||
                   (b.kind==Grass::KindFern    && lodDist<1200.f) ||
                   (b.kind==Grass::KindCattail && lodDist<1500.f))) {
        const float lod0Cut = (b.kind==Grass::KindFlower) ? 320.f :
                              (b.kind==Grass::KindFern   ? 420.f : 500.f);
        links = (lodDist < lod0Cut || floraMeshLod0Verts == floraMeshLod1Verts)
                  ? Grass::FloraMeshLod0Link
                  : Grass::FloraMeshLod1Link;
        } else if(useFlora3d && b.kind==Grass::KindFlower) {
        links = uint8_t(lodDist<1400.f ? Grass::Flora3DNearLink : Grass::Flora3DFarLink);
        } else if(b.kind==0 && byLinkSq) {
        const auto& sp = slotParams[b.slot];
        const auto  fl = static_cast<Grass::FloraStyle>(sp.flora);
        const bool  lushMeadow = (fl==Grass::FloraStyle::Meadow || fl==Grass::FloraStyle::Swamp ||
                                 (fl==Grass::FloraStyle::None && sp.density>=0.85f));
        const bool  woodland   = (fl==Grass::FloraStyle::Forest);
        if(clumpFold && lushMeadow && lodDist<60.f)
          links = Grass::Clump3MacroLink;
        else if(clumpFold && lushMeadow && lodDist<180.f)
          links = Grass::Clump3UltraLink;
        else if(clumpFold && lushMeadow && lodDist<550.f)
          links = Grass::Clump3NearLink;
        else if(clumpFold && woodland && lodDist<60.f)
          links = Grass::Clump2MacroLink;
        else if(clumpFold && woodland && lodDist<240.f)
          links = Grass::Clump2NearLink;
        else if(clumpFold && (lushMeadow || woodland) && lodDist<1400.f)
          links = Grass::Clump2MidLink;
        else if(lodDist<450.f)
          links = Grass::UltraNearLink;
        else
          links = Grass::broadLinks(dist);
        } else {
        links = byLinkSq ? Grass::broadLinks(dist) : segments;
        }
      const uint8_t* r0       = c.ranks.data()+b.first;
      const auto     count    = uint32_t(std::lower_bound(r0, r0+b.count, rk, [](uint8_t r, size_t lim) { return size_t(r)<lim; }) - r0);
      if(b.slot>=slotTex.size() || slotTex[b.slot]==nullptr || count==0)
        continue;
      if(hasGroup && (curSlot!=b.slot || curKind!=b.kind))
        flushGroup();
      if(waste && !c.cpu.empty()) {
        Grass::WasteRule rule;
        rule.full        = fine ? FineFull   : ring.full;
        rule.fadeFrom    = fine ? Grass::FineFade : ring.fadeFrom;
        rule.radius      = fine ? FineRadius : ring.radius;
        rule.cellRadius  = ring.radius;
        rule.rankShare   = RankShare;
        rule.rootsBeyond = RootsBeyond;
        rule.fine        = fine;
        rule.heightStep  = Grass::heightStep(b.kind);
        Grass::WasteCell wc;
        wc.origin = Vec3(float(c.cx)*CellCm - float(Grass::CellMargin/Grass::Unit), float(c.minY)/float(Grass::Unit),
                         float(c.cz)*CellCm - float(Grass::CellMargin/Grass::Unit));
        wc.x0     = float(c.cx)*CellCm;
        wc.z0     = float(c.cz)*CellCm;
        wc.size   = CellCm;
        wc.minY   = min.y;
        wc.maxY   = max.y;
        wc.pad    = pad;
        wc.dist   = c.dist;
        Grass::countWaste(st.waste, fr, cam, rule, wc, std::span<const Grass::Blade>(c.cpu.data()+b.first, count), links);
        }
      curSlot  = b.slot;
      curKind  = b.kind;
      hasGroup = true;
      auto& n  = byLinkN[links-1];
      byLink[links-1][n++] = SqRange{b.first, count};
      }
    flushGroup();
    }

  if(!draws.empty()) {
    // The draws keep their original offsets into spanCpu. Stable ordering keeps each cell's batches in order.
    Grass::orderDraws(draws);
    // Draw pure opaque plain grass (early_fragment_tests) first, followed by solid 3D volumetric flora meshes
    // (early_fragment_tests, 0 discard), and distant alpha-tested cards/ears last — only 2 pipeline switches!
    if(!Grass::orderOff() && !Grass::plainOff()) {
      auto drawGroup = [](const Draw& d) -> int {
        if(d.kind < Grass::KindEar)
          return 0;
        if(Grass::isFloraMeshLink(d.links))
          return 1;
        return 2;
        };
      std::stable_sort(draws.begin(), draws.end(), [&](const Draw& a, const Draw& b) {
        return drawGroup(a) < drawGroup(b);
        });
      }

    auto&        device   = Resources::device();
    const auto   packAt   = std::find(Grass::PackSizes.begin(), Grass::PackSizes.end(), st.pack);
    const size_t packSlot = size_t(packAt-Grass::PackSizes.begin());
    auto&        ibo      = packBuffers[packSlot];
    if(ibo.isEmpty())
      ibo = device.ibo(Grass::packIndices(st.pack));
    if(!floraMeshVertsGpu.isEmpty()) {
      auto& fIbo = floraMeshIbo[packSlot];
      if(fIbo.isEmpty())
        fIbo = device.ibo(Grass::floraMeshIboIndices(std::max(floraMeshLod0Verts, floraMeshLod1Verts), st.pack));
      drawFloraMeshIbo = &fIbo;
      }
    if(!Grass::gpuCullEnabled()) {
      auto&        buf    = spanGpu[fId];
      const size_t bytes  = spanCpu.size()*sizeof(uint32_t);
      if(buf.byteSize()<bytes) {
        Resources::recycle(std::move(buf));
        buf = device.ssbo(BufferHeap::Upload, Uninitialized, std::max<size_t>(bytes+bytes/2, 4096));
        }
      buf.update(spanCpu.data(), 0, bytes);
      }

    drawIbo = &ibo;
    drawIndirect = uploadIndirect(draws, fId, st.pack);
    }
  st.draws = draws.size();
  last = st;
  scene.setGrassDrawn(st.drawn>0);
  if(timeDraw)
    prepareNs = elapsedNs(t0);
  }

void GrassField::draw(Encoder<CommandBuffer>& cmd, uint8_t fId, bool historyOwner) {
  const auto t0 = prepareNs!=0 ? Clock::now() : Clock::time_point();
  if(!draws.empty()) {
    const auto& ibo = *drawIbo;
    const auto  pack = last.pack;
    const auto& shaders = Shaders::inst();
    const bool cull = Grass::gpuCullEnabled();
    const auto& grass      = cull ? shaders.grassCulled      : shaders.grass;
    const auto& grassFlora = cull ? shaders.grassFloraCulled : shaders.grassFlora;
    const auto& grassMesh  = cull ? shaders.grassMeshCulled  : shaders.grassMesh;
    const Cell* cellBound  = nullptr;
    size_t      slotBound  = size_t(-1);
    int         pipeBound  = -1; // 0 = plain opaque, 1 = cards/ears (discard), 2 = true 3D flora meshes (early-Z)
    auto bindPipe = [&](int mode) {
      cmd.setPipeline((mode==0 ? grass : (mode==2 ? grassMesh : grassFlora))[historyOwner]);
      cmd.setBinding(0, scene.uboGlobal[SceneGlobals::V_Main]);
      cmd.setBinding(4, cull ? cullGpu[fId].compact : spanGpu[fId]);
      if(cull)
        cmd.setBinding(5, cullGpu[fId].windows);
      if(scene.envFieldTex!=nullptr && !scene.envFieldTex->isEmpty())
        cmd.setBinding(6, *scene.envFieldTex, Sampler::bilinear(ClampMode::ClampToEdge));
      else
        cmd.setBinding(6, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
      if(scene.grassBendTex!=nullptr && !scene.grassBendTex->isEmpty())
        cmd.setBinding(7, *scene.grassBendTex, Sampler::bilinear(ClampMode::ClampToEdge));
      else
        cmd.setBinding(7, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
      if(scene.grassBendPrevTex!=nullptr && !scene.grassBendPrevTex->isEmpty())
        cmd.setBinding(8, *scene.grassBendPrevTex, Sampler::bilinear(ClampMode::ClampToEdge));
      else
        cmd.setBinding(8, Resources::fallbackBlack(), Sampler::bilinear(ClampMode::ClampToEdge));
      Sampler sClamp = Sampler::anisotrophy();
      sClamp.setClamping(ClampMode::ClampToEdge);
      if(mode==0) {
        cmd.setBinding(9,  bladeAlbedo!=nullptr ? *bladeAlbedo : Resources::fallbackBlack(), sClamp);
        cmd.setBinding(10, bladeNormal!=nullptr ? *bladeNormal : Resources::fallbackBlack(), sClamp);
        cmd.setBinding(11, bladeOrm   !=nullptr ? *bladeOrm    : Resources::fallbackBlack(), sClamp);
        } else if(mode==2) {
        cmd.setBinding(9,  floraMeshVertsGpu);
        cmd.setBinding(10, floraMeshIdxGpu);
        cmd.setBinding(11, floraMeshAlbedo!=nullptr ? *floraMeshAlbedo : Resources::fallbackBlack(), sClamp);
        cmd.setBinding(12, floraMeshNormal!=nullptr ? *floraMeshNormal : Resources::fallbackBlack(), sClamp);
        cmd.setBinding(13, floraMeshOrm   !=nullptr ? *floraMeshOrm    : Resources::fallbackBlack(), sClamp);
        } else {
        cmd.setBinding(9,  floraAlbedo!=nullptr ? *floraAlbedo : Resources::fallbackBlack(), sClamp);
        cmd.setBinding(10, floraNormal!=nullptr ? *floraNormal : Resources::fallbackBlack(), sClamp);
        cmd.setBinding(11, floraOrm   !=nullptr ? *floraOrm    : Resources::fallbackBlack(), sClamp);
        }
      cellBound = nullptr;
      slotBound = size_t(-1);
      pipeBound = mode;
      };
    const bool vBladeOn = !Grass::vBladeOff();
    for(size_t i=0; i<draws.size(); ++i) {
      const auto& dr = draws[i];
      const int mode = Grass::isFloraMeshLink(dr.links) ? 2 :
                       ((dr.kind < Grass::KindEar && !Grass::plainOff()) ? 0 : 1);
      if(mode!=pipeBound)
        bindPipe(mode);
      const auto& c = *dr.cell;
      const auto& p = slotParams[dr.slot];
      Push push;
      push.origin       = Grass::bladeOrigin(c.cx, c.cz, c.minY);
      push.wind         = p.wind;
      push.translucency = p.translucency;
      push.table        = cull ? uint32_t(i) : dr.table;
      const bool useBladeTex     = (mode==0) && !Grass::bladeTexOff() && bladeAlbedo!=nullptr;
      const bool useFloraTex     = (mode==1) && (dr.kind==Grass::KindFlower) && !Grass::flora3dOff() && floraAlbedo!=nullptr;
      const bool useFloraMeshTex = (mode==2) && floraMeshTextured && floraMeshAlbedo!=nullptr;
      const uint32_t vBit        = (mode==0 && vBladeOn) ? 0x200u : 0u;
      push.segments     = uint32_t(dr.links) | ((useBladeTex || useFloraTex || useFloraMeshTex) ? 0x100u : 0u) | vBit;
      push.pack         = pack;
      push.kind         = dr.kind;
      push.shape        = Grass::bladeShape(dr.fine(), FineFull);
      const auto* sward = slotSward[dr.slot];
      push.swardK       = (sward!=nullptr && p.tile>0.f) ? 1.f/p.tile : 0.f;
      if(cellBound!=&c) {
        cmd.setBinding(1, c.gpu);
        cellBound = &c;
        }
      if(slotBound!=dr.slot) {
        cmd.setBinding(2, *slotTex[dr.slot], Sampler::trillinear());
        cmd.setBinding(3, sward!=nullptr ? *sward : *slotTex[dr.slot], Sampler::trillinear());
        slotBound = dr.slot;
        }
      cmd.setPushData(push);
      if(mode==2) {
        const auto&    fIbo     = *drawFloraMeshIbo;
        const uint32_t vertsPer = (dr.links == Grass::FloraMeshLod1Link) ? floraMeshLod1Verts : floraMeshLod0Verts;
        if(drawIndirect!=nullptr)
          cmd.drawIndexedIndirect(fIbo, *drawIndirect, i*sizeof(DrawIndexedIndirectCommand));
        else
          cmd.draw(nullptr, fIbo, 0, size_t(vertsPer)*pack, 0, dr.instances);
        } else if(drawIndirect!=nullptr)
        cmd.drawIndexedIndirect(ibo, *drawIndirect, i*sizeof(DrawIndexedIndirectCommand));
      else
        cmd.draw(nullptr, ibo, Grass::packIndexOffset(dr.links, pack), Grass::packIndexCount(dr.links, pack), 0, dr.instances);
      }
    }
  if(prepareNs!=0) {
    // Only the first draw contributes to the diagnostic, even when history verification replays this list.
    drawNs += prepareNs + elapsedNs(t0);
    prepareNs = 0;
    if(++drawFrames==WasteEvery-1) {
      last.drawUs = size_t(drawNs/(1000u*drawFrames));
      drawNs      = 0;
      drawFrames  = 0;
      }
    }
  }
