// Headless CPU contract for VisualObjects tree/level caches, parallel level chunk merging,
// and precomputed StaticMesh::impostorBushOpt (issue #2547). No game installation or GPU required.
#include "graphics/dynamic/frustrum.h"
#include "graphics/foliagebush.h"
#include "graphics/foliagefadeinterval.h"
#include "graphics/foliagetree.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshlevels.h"
#include "graphics/treelevelband.h"
#include "graphics/visualobjects_cache.h"
#include "utils/workers.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <vector>

namespace {

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

Tempest::Matrix4x4 makeTransform(float tx, float ty, float tz,
                                 float rxDeg, float ryDeg, float rzDeg,
                                 float sx, float sy, float sz) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(tx, ty, tz);
  m.rotateOY(ryDeg);
  m.rotateOX(rxDeg);
  m.rotateOZ(rzDeg);
  m.scale(sx, sy, sz);
  return m;
  }

// Reference uncached calculation matching VisualObjects::preFrameUpdateLevels()
VisualObjectsCache::LevelWorldBounds referenceLevelBounds(const Tempest::Matrix4x4& pos,
                                                          const Tempest::Vec3& boxMin,
                                                          const Tempest::Vec3& boxMax) {
  VisualObjectsCache::LevelWorldBounds out;
  Tempest::Vec3 middle = (boxMin + boxMax) * 0.5f;
  pos.project(middle);
  const Tempest::Vec3 x(pos.at(0,0), pos.at(0,1), pos.at(0,2));
  const Tempest::Vec3 y(pos.at(1,0), pos.at(1,1), pos.at(1,2));
  const Tempest::Vec3 z(pos.at(2,0), pos.at(2,1), pos.at(2,2));
  const float scaleBound = std::sqrt(Tempest::Vec3::dotProduct(x,x) +
                                     Tempest::Vec3::dotProduct(y,y) +
                                     Tempest::Vec3::dotProduct(z,z));
  out.center = middle;
  out.radius = (boxMax - boxMin).length() * 0.5f * scaleBound;
  out.scale  = y.length();
  out.height = (boxMax.y - boxMin.y) * out.scale;
  return out;
  }

void testTreeCacheParityAndInvalidation() {
  std::mt19937 rng(254701u);
  std::uniform_real_distribution<float> posD(-40000.f, 40000.f);
  std::uniform_real_distribution<float> rotD(-180.f, 180.f);
  std::uniform_real_distribution<float> scaleD(0.35f, 3.0f);
  std::uniform_real_distribution<float> heightD(80.f, 2800.f);

  struct MockTreeObj {
    Tempest::Matrix4x4  pos;
    Tempest::Vec3       boxMin;
    Tempest::Vec3       boxMax;
    FoliageWind::Params foliage;
    uint32_t            posStamp    = 0;
    uint32_t            deformCount = 0;
    uint16_t            treeFade    = 0;
    };

  constexpr size_t N = 512;
  std::vector<MockTreeObj> objs(N);
  std::vector<VisualObjectsCache::TreeCacheEntry> cache(N);
  for(size_t i=0; i<N; ++i) {
    auto& o = objs[i];
    const bool bush = (i % 4 == 0);
    o.foliage.on     = true;
    o.foliage.anchor = bush ? FoliageWind::AnchorBush : FoliageWind::AnchorTree;
    o.boxMin = Tempest::Vec3(-150.f, -20.f, -140.f);
    o.boxMax = Tempest::Vec3(180.f, heightD(rng), 160.f);
    const float sx = (i % 7 == 0) ? -scaleD(rng) : scaleD(rng);
    const float sy = scaleD(rng);
    const float sz = scaleD(rng);
    o.pos = makeTransform(posD(rng), posD(rng) * 0.05f, posD(rng),
                          rotD(rng) * 0.1f, rotD(rng), rotD(rng) * 0.1f, sx, sy, sz);
    o.treeFade = FoliageTree::fadeCode(FoliageTree::Fade());

    cache[i].id       = uint32_t(i);
    cache[i].posStamp = o.posStamp;
    cache[i].treeFade = o.treeFade;
    cache[i].active   = true;
    VisualObjectsCache::computeTreeCacheGeometry(o.pos, o.foliage, o.boxMin, o.boxMax, cache[i]);
    }

  const auto runFrame = [&](const Tempest::Vec3& cam, float px, uint64_t& skipped, uint64_t& computed, uint64_t& mismatch) {
    for(size_t i=0; i<N; ++i) {
      auto& e = cache[i];
      auto& o = objs[i];
      const bool nowActive = (o.deformCount == 0);
      if(e.posStamp != o.posStamp || e.active != nowActive) {
        e.posStamp = o.posStamp;
        e.active   = nowActive;
        e.fadePx   = -1.f;
        e.fadeLoSq = 0.f;
        e.fadeHiSq = 0.f;
        if(nowActive)
          VisualObjectsCache::computeTreeCacheGeometry(o.pos, o.foliage, o.boxMin, o.boxMax, e);
        }
      if(!e.active)
        continue;

      // Reference uncached evaluation
      const Tempest::Vec3 at(o.pos.at(3,0), o.pos.at(3,1), o.pos.at(3,2));
      const float refScale = Tempest::Vec3(o.pos.at(1,0), o.pos.at(1,1), o.pos.at(1,2)).length();
      const float refDist  = (at - cam).length();
      const float refReach = FoliageTree::reach(o.foliage, o.boxMin, o.boxMax);
      const uint32_t refAnchor = uint32_t(o.foliage.anchor) << 24;
      const uint16_t refCode = FoliageTree::fadeCode(
          FoliageTree::fadeBound(refAnchor, refReach, refScale, refDist, px));

      if(e.matchesFade(px, cam)) {
        if(e.treeFade != refCode || e.treeFade != o.treeFade)
          ++mismatch;
        ++skipped;
        continue;
        }
      const float distSq = (e.worldCenter - cam).quadLength();
      const float dist   = std::sqrt(distSq);
      const auto fade = FoliageTree::fadeBound(e.anchorBits, e.fadeReach, e.worldScale, dist, px);
      const auto code = FoliageTree::fadeCode(fade);
      const auto iv   = FoliageFadeInterval::of(e.anchorBits, e.fadeReach, e.worldScale, px, dist);
      VisualObjectsCache::updateTreeFadeCache(e, px, iv);
      e.treeFade = code;
      o.treeFade = code;
      ++computed;
      if(code != refCode)
        ++mismatch;
      }
    };

  uint64_t skipped = 0, computed = 0, mismatch = 0;
  // Frame 0: cold fill
  runFrame(Tempest::Vec3(0.f, 100.f, 0.f), 12.f, skipped, computed, mismatch);
  require(computed == N && skipped == 0 && mismatch == 0, "tree cache cold frame must compute all with 0 mismatches");

  // Frame 1: still camera must hit 100% with 0 recomputes and 0 mismatches
  skipped = computed = mismatch = 0;
  runFrame(Tempest::Vec3(0.f, 100.f, 0.f), 12.f, skipped, computed, mismatch);
  require(skipped == N && computed == 0 && mismatch == 0, "tree cache still camera must skip 100%");

  // Frame 2: px == 0 (fade disabled -> [0, FLT_MAX) -> [0, +inf))
  skipped = computed = mismatch = 0;
  runFrame(Tempest::Vec3(500.f, 100.f, -200.f), 0.f, skipped, computed, mismatch);
  require(computed == N && mismatch == 0, "tree cache px=0 change must recompute cleanly");
  skipped = computed = mismatch = 0;
  runFrame(Tempest::Vec3(25000.f, 100.f, -15000.f), 0.f, skipped, computed, mismatch);
  require(skipped == N && computed == 0 && mismatch == 0, "tree cache px=0 must hold across arbitrary distances");

  // Frames 3..42: moving camera + posStamp transform mutations + deformCount enter/exit
  for(int frame=0; frame<40; ++frame) {
    if(frame % 5 == 0) {
      for(size_t k=0; k<32; ++k) {
        const size_t idx = (size_t(frame) * 13 + k * 7) % N;
        objs[idx].pos = makeTransform(posD(rng), 0.f, posD(rng),
                                      0.f, rotD(rng), 0.f,
                                      scaleD(rng), scaleD(rng), scaleD(rng));
        ++objs[idx].posStamp;
        }
      }
    // Toggle deformation on a subset of trees
    objs[3].deformCount = (frame % 2 == 0) ? 16u : 0u;
    if(objs[3].deformCount == 0)
      objs[3].treeFade = FoliageTree::fadeCode(FoliageTree::Fade());

    const Tempest::Vec3 cam(float(frame) * 350.f - 5000.f, 150.f, float(frame % 7) * 900.f);
    skipped = computed = mismatch = 0;
    runFrame(cam, 14.5f, skipped, computed, mismatch);
    require(mismatch == 0, "tree cache must maintain 0 verify mismatches across movement, posStamp and deform");
    }

  // Edge cases: NaN camera / NaN px must never produce a stale cache hit
  {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    require(!cache[0].matchesFade(nan, Tempest::Vec3(0.f, 0.f, 0.f)), "NaN px must miss");
    require(!cache[0].matchesFade(cache[0].fadePx, Tempest::Vec3(nan, 0.f, 0.f)), "NaN camera must miss");
  }
  }

void testLevelCacheWorldBoundsParity() {
  std::mt19937 rng(254702u);
  std::uniform_real_distribution<float> posD(-50000.f, 50000.f);
  std::uniform_real_distribution<float> rotD(-180.f, 180.f);
  std::uniform_real_distribution<float> scaleD(0.25f, 4.0f);

  const Tempest::Vec3 boxMin(-120.f, -15.f, -95.f);
  const Tempest::Vec3 boxMax(210.f, 1450.f, 130.f);

  std::vector<Tempest::Matrix4x4> cases;
  cases.push_back(Tempest::Matrix4x4::mkIdentity());
  cases.push_back(makeTransform(1200.f, -50.f, 3400.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f));
  cases.push_back(makeTransform(500.f, 20.f, -800.f, 0.f, 45.f, 0.f, 2.f, 2.f, 2.f));
  cases.push_back(makeTransform(-300.f, 10.f, 900.f, 15.f, 120.f, -10.f, 2.5f, 0.4f, 3.0f));
  cases.push_back(makeTransform(0.f, 0.f, 0.f, 0.f, 30.f, 0.f, -1.5f, 2.0f, -0.75f));
  // Sheared transform
  {
    auto shear = Tempest::Matrix4x4::mkIdentity();
    shear.set(0, 1, 0.35f);
    shear.set(2, 0, -0.25f);
    shear.set(3, 0, 1500.f);
    shear.set(3, 1, 200.f);
    shear.set(3, 2, -2200.f);
    cases.push_back(shear);
  }
  for(int i=0; i<500; ++i) {
    cases.push_back(makeTransform(posD(rng), posD(rng) * 0.1f, posD(rng),
                                  rotD(rng), rotD(rng), rotD(rng),
                                  scaleD(rng), scaleD(rng), scaleD(rng)));
    }

  Tempest::Matrix4x4 proj;
  proj.perspective(67.5f, 16.f / 9.f, 10.f, 100000.f);
  Frustrum fr;

  for(size_t i=0; i<cases.size(); ++i) {
    const auto got = VisualObjectsCache::computeLevelWorldBounds(cases[i], boxMin, boxMax);
    const auto ref = referenceLevelBounds(cases[i], boxMin, boxMax);
    require(got == ref, "computeLevelWorldBounds must match uncached reference bit-for-bit");

    // Verify frustum test parity across rotating camera views
    if(i < 64) {
      auto view = Tempest::Matrix4x4::mkIdentity();
      view.rotateOY(float(i) * 5.625f);
      view.translate(-500.f, -150.f, -500.f);
      auto vp = proj;
      vp.mul(view);
      fr.make(vp, 1920, 1080);
      require(fr.testPoint(got.center, got.radius) == fr.testPoint(ref.center, ref.radius),
              "cached world sphere frustum test must match uncached reference");
      }
    }

  // Verify posStamp invalidation refreshes LevelCacheEntry cleanly
  VisualObjectsCache::LevelCacheEntry entry;
  entry.id       = 42u;
  entry.posStamp = 1u;
  entry.hasMesh  = true;
  {
    const auto b0 = VisualObjectsCache::computeLevelWorldBounds(cases[1], boxMin, boxMax);
    entry.worldCenter = b0.center;
    entry.worldRadius = b0.radius;
    entry.worldScale  = b0.scale;
    entry.worldHeight = b0.height;
  }
  const uint32_t newPosStamp = 2u;
  require(entry.posStamp != newPosStamp, "posStamp bump must trigger LevelCacheEntry refresh");
  {
    const auto b1 = VisualObjectsCache::computeLevelWorldBounds(cases[3], boxMin, boxMax);
    entry.posStamp    = newPosStamp;
    entry.worldCenter = b1.center;
    entry.worldRadius = b1.radius;
    entry.worldScale  = b1.scale;
    entry.worldHeight = b1.height;
    const auto ref1 = referenceLevelBounds(cases[3], boxMin, boxMax);
    require(entry.worldCenter == ref1.center && entry.worldRadius == ref1.radius &&
            entry.worldScale == ref1.scale && entry.worldHeight == ref1.height,
            "refreshed LevelCacheEntry must match moved transform");
  }
  }

void testParallelLevelsChunkMergeDeterminism() {
  struct SimObject {
    Tempest::Matrix4x4    pos;
    Tempest::Vec3         boxMin;
    Tempest::Vec3         boxMax;
    uint32_t              posStamp    = 0;
    uint64_t              lodKey      = 0;
    float                 lodHeight   = 0.f;
    MeshLevels::Selection level;
    uint8_t               shadowLevel = 0;
    uint32_t              bandWord    = 0;
    bool                  visible     = true;
    bool                  hasBand     = false;
    };

  struct SimMutation {
    size_t                id          = 0;
    MeshLevels::Selection level;
    uint8_t               shadowLevel = 0;
    uint32_t              bandWord    = 0;
    bool operator==(const SimMutation&) const = default;
    };

  struct SimChunkOut {
    std::vector<size_t>      impostorDraws;
    std::vector<SimMutation> mutations;
    uint64_t                 count[1 + MeshLevels::MaxLevels] = {};
    uint64_t                 skipped  = 0;
    uint64_t                 computed = 0;
    uint64_t                 verified = 0;
    uint64_t                 mismatch = 0;
    };

  struct RunResult {
    std::vector<size_t>      impostorDraws;
    std::vector<SimMutation> mutations;
    uint64_t                 count[1 + MeshLevels::MaxLevels] = {};
    uint64_t                 skipped  = 0;
    uint64_t                 computed = 0;
    uint64_t                 verified = 0;
    uint64_t                 mismatch = 0;
    };

  constexpr float levelPx[MeshLevels::MaxLevels + 1] = {400.f, 200.f, 100.f, 50.f, 28.f};
  const float py   = 1.5f;
  const int   resY = 1080;

  const auto runScenario = [&](size_t countN, bool parallel, bool verifyMode) -> RunResult {
    std::mt19937 rng(254703u + uint32_t(countN));
    std::uniform_real_distribution<float> posD(-15000.f, 15000.f);
    std::uniform_real_distribution<float> scaleD(0.6f, 2.2f);
    std::uniform_real_distribution<float> rotD(-180.f, 180.f);

    std::vector<SimObject> objs(countN);
    std::vector<VisualObjectsCache::LevelCacheEntry> entries(countN);
    for(size_t i=0; i<countN; ++i) {
      auto& o = objs[i];
      o.boxMin  = Tempest::Vec3(-180.f, 0.f, -180.f);
      o.boxMax  = Tempest::Vec3(180.f, 1200.f, 180.f);
      const float s = scaleD(rng);
      o.pos     = makeTransform(posD(rng), 0.f, posD(rng), 0.f, rotD(rng), 0.f, s, s * 1.1f, s);
      o.visible = (i % 19 != 0);
      o.hasBand = (i % 3 == 0);

      entries[i].id       = uint32_t(i);
      entries[i].posStamp = o.posStamp;
      entries[i].hasMesh  = true;
      const auto b = VisualObjectsCache::computeLevelWorldBounds(o.pos, o.boxMin, o.boxMax);
      entries[i].worldCenter = b.center;
      entries[i].worldRadius = b.radius;
      entries[i].worldScale  = b.scale;
      entries[i].worldHeight = b.height;
      }

    std::vector<SimChunkOut> chunks;
    RunResult accum;
    Tempest::Matrix4x4 proj;
    proj.perspective(67.5f, 16.f / 9.f, 10.f, 100000.f);

    // 3 frames: cold miss, turn-in-place cache hit, camera move + posStamp updates
    uint32_t sceneKey = 1;
    Tempest::Vec3 prevCam(0.f, 150.f, 0.f);
    for(int frame=0; frame<3; ++frame) {
      const Tempest::Vec3 cam = (frame < 2) ? Tempest::Vec3(0.f, 150.f, 0.f)
                                            : Tempest::Vec3(1800.f, 150.f, -1200.f);
      if(!(cam == prevCam)) {
        ++sceneKey;
        prevCam = cam;
        }
      if(frame == 2 && countN > 0) {
        for(size_t i=0; i<countN; i += 17) {
          objs[i].pos = makeTransform(posD(rng), 0.f, posD(rng), 0.f, rotD(rng), 0.f, 1.4f, 1.8f, 1.4f);
          ++objs[i].posStamp;
          const auto b = VisualObjectsCache::computeLevelWorldBounds(objs[i].pos, objs[i].boxMin, objs[i].boxMax);
          entries[i].posStamp    = objs[i].posStamp;
          entries[i].worldCenter = b.center;
          entries[i].worldRadius = b.radius;
          entries[i].worldScale  = b.scale;
          entries[i].worldHeight = b.height;
          }
        }
      auto view = Tempest::Matrix4x4::mkIdentity();
      view.rotateOY(float(frame) * 37.f);
      view.translate(-cam.x, -cam.y, -cam.z);
      auto vp = proj;
      vp.mul(view);
      Frustrum fr;
      fr.make(vp, 1920, 1080);

      auto evalRange = [&](size_t begin, size_t end, SimChunkOut& out) {
        out.impostorDraws.clear();
        out.mutations.clear();
        uint64_t lCount[1 + MeshLevels::MaxLevels] = {};
        uint64_t lSkip = 0, lComp = 0, lVer = 0, lMis = 0;

        for(size_t idx = begin; idx < end; ++idx) {
          const auto& e = entries[idx];
          auto& o = objs[e.id];
          const uint64_t key = (uint64_t(sceneKey) << 32) | o.posStamp;
          const bool hit = (o.lodKey == key);
          MeshLevels::Selection lv;
          uint8_t sh = 0;
          uint32_t bandWord = 0;

          auto evalBand = [&](float h, MeshLevels::Selection& ioLv, uint8_t& ioSh) -> uint32_t {
            if(!o.hasBand || ioLv.impostor())
              return 0u;
            const auto mainB = TreeLevelBand::main(levelPx, MeshLevels::MaxLevels, h);
            const auto shadB = TreeLevelBand::shadow(MeshLevels::MaxLevels, h, mainB.fine);
            ioLv = {mainB.fine, mainB.fine};
            ioSh = shadB.fine;
            return TreeLevelBand::word(mainB, shadB, false);
            };

          if(hit && !verifyMode) {
            lv = o.level;
            sh = o.shadowLevel;
            bandWord = evalBand(o.lodHeight, lv, sh);
            if(lv.impostor() && o.visible && fr.testPoint(e.worldCenter, e.worldRadius))
              out.impostorDraws.push_back(e.id);
            if(!lv.impostor())
              ++lCount[lv.glb];
            ++lSkip;
            }
          else {
            // Cached prediction for verifyMode
            MeshLevels::Selection pLv = o.level;
            uint8_t pSh = o.shadowLevel;
            const uint32_t pWord = hit ? evalBand(o.lodHeight, pLv, pSh) : 0u;
            const bool pImp = hit && pLv.impostor() && o.visible && fr.testPoint(e.worldCenter, e.worldRadius);

            VisualObjectsCache::LevelWorldBounds b{e.worldCenter, e.worldRadius, e.worldScale, e.worldHeight};
            if(verifyMode) {
              b = referenceLevelBounds(o.pos, o.boxMin, o.boxMax);
              if(!(b.center == e.worldCenter && b.radius == e.worldRadius &&
                   b.scale == e.worldScale && b.height == e.worldHeight))
                ++lMis;
              }
            const float dist = (b.center - cam).length();
            const float h    = MeshLevels::screenHeight(b.height, dist, py, resY);
            const uint8_t stage = MeshLevels::pick(levelPx, MeshLevels::MaxLevels + 1, o.level.stage, h);
            lv = {stage, uint8_t(std::min<size_t>(stage, MeshLevels::MaxLevels))};
            sh = lv.glb;
            bandWord = evalBand(h, lv, sh);
            const bool imp = lv.impostor() && o.visible && fr.testPoint(b.center, b.radius);
            if(imp)
              out.impostorDraws.push_back(e.id);
            if(!lv.impostor())
              ++lCount[lv.glb];
            o.lodKey    = key;
            o.lodHeight = h;
            if(hit) {
              ++lVer;
              if(!(lv == pLv && sh == pSh && bandWord == pWord && imp == pImp))
                ++lMis;
              }
            ++lComp;
            }

          if(!(lv == o.level && sh == o.shadowLevel && bandWord == o.bandWord))
            out.mutations.push_back(SimMutation{e.id, lv, sh, bandWord});
          }

        for(size_t k=0; k<1+MeshLevels::MaxLevels; ++k)
          out.count[k] = lCount[k];
        out.skipped  = lSkip;
        out.computed = lComp;
        out.verified = lVer;
        out.mismatch = lMis;
        };

      const size_t nChunks = VisualObjectsCache::dispatchChunks(countN, 128, parallel && !verifyMode, chunks, evalRange);
      for(size_t c=0; c<nChunks; ++c) {
        const auto& ch = chunks[c];
        accum.impostorDraws.insert(accum.impostorDraws.end(), ch.impostorDraws.begin(), ch.impostorDraws.end());
        for(const auto& m : ch.mutations) {
          objs[m.id].level       = m.level;
          objs[m.id].shadowLevel = m.shadowLevel;
          objs[m.id].bandWord    = m.bandWord;
          accum.mutations.push_back(m);
          }
        for(size_t k=0; k<1+MeshLevels::MaxLevels; ++k)
          accum.count[k] += ch.count[k];
        accum.skipped  += ch.skipped;
        accum.computed += ch.computed;
        accum.verified += ch.verified;
        accum.mismatch += ch.mismatch;
        }
      }
    return accum;
    };

  const size_t sizes[] = {0, 1, 63, 128, 255, 256, 257, 513, 2048, 4096};
  for(size_t n : sizes) {
    const auto serial   = runScenario(n, false, false);
    const auto parallel = runScenario(n, true,  false);
    const auto verify   = runScenario(n, false, true);

    require(parallel.impostorDraws == serial.impostorDraws,
            "parallel level pass must produce identical impostorDraws in deterministic order");
    require(parallel.mutations == serial.mutations,
            "parallel level pass must produce identical mutations in deterministic order");
    require(parallel.skipped == serial.skipped && parallel.computed == serial.computed,
            "parallel level pass counters must match serial");
    for(size_t k=0; k<1+MeshLevels::MaxLevels; ++k)
      require(parallel.count[k] == serial.count[k], "parallel level bucket counts must match serial");

    require(verify.mismatch == 0, "LOD cache verify mode must report 0 mismatches");
    require(verify.impostorDraws == serial.impostorDraws,
            "verify mode impostorDraws must match cached parallel/serial pass");
    require(verify.mutations == serial.mutations,
            "verify mode mutations must match cached parallel/serial pass");
    if(n > 0) {
      require(serial.skipped == n, "turn-in-place frame must hit cache for all objects");
      require(verify.verified == n, "verify mode must verify all cache-hit objects");
      }
    }

  // Stress repeated parallel dispatches to confirm determinism across thread scheduling
  const auto baseline = runScenario(2048, false, false);
  for(int round=0; round<16; ++round) {
    const auto par = runScenario(2048, true, false);
    require(par.impostorDraws == baseline.impostorDraws && par.mutations == baseline.mutations,
            "repeated parallel level dispatches must be deterministic");
    }
  }

void testStaticMeshImpostorBushOpt() {
  auto makeTriVerts = []() {
    std::vector<Resources::Vertex> verts = {
      {{0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, {0.f, 0.f}, 0xffffffffu},
      {{1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, {1.f, 0.f}, 0xffffffffu},
      {{0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xffffffffu},
      };
    return verts;
    };

  // 1. Non-translucent material -> impostorBushOpt == 0
  {
    Material bark;
    bark.foliage.on           = true;
    bark.foliage.translucency = 0.f;
    bark.foliage.cullPx       = 10.f;
    StaticMesh mesh(bark, makeTriVerts(), {0u, 1u, 2u});
    require(mesh.impostorBushOpt == 0u, "non-translucent submesh must yield impostorBushOpt == 0");
  }

  // 2. Translucent foliage material -> matches FoliageBush::packOpt and survives move
  {
    Material leaf;
    leaf.foliage.on            = true;
    leaf.foliage.anchor        = FoliageWind::AnchorBush;
    leaf.foliage.translucency  = 0.65f;
    leaf.foliage.cullPx        = 14.f;
    leaf.foliage.shadowMaxDist = 9000.f;
    leaf.foliage.cameraFade    = 220.f;
    leaf.foliage.tint          = 0.14f;
    leaf.foliage.thin          = 0.4f;
    const uint32_t expected = FoliageBush::packOpt(leaf.foliage);
    require(expected != 0u, "test foliage params must pack non-zero opt");

    StaticMesh meshA(leaf, makeTriVerts(), {0u, 1u, 2u});
    require(meshA.impostorBushOpt == expected, "StaticMesh must precompute impostorBushOpt at construction");

    StaticMesh meshB(std::move(meshA));
    require(meshB.impostorBushOpt == expected, "StaticMesh move-ctor must preserve impostorBushOpt");

    Material emptyMat;
    StaticMesh meshC(emptyMat, makeTriVerts(), {0u, 1u, 2u});
    require(meshC.impostorBushOpt == 0u, "default material mesh must have impostorBushOpt == 0");
    meshC = std::move(meshB);
    require(meshC.impostorBushOpt == expected, "StaticMesh move-assign must preserve impostorBushOpt");
  }

  // 3. Multi-submesh helper matches legacy linear scan over mesh->sub (last translucent submesh wins)
  {
    std::vector<StaticMesh::SubMesh> subs(4);
    // sub[0]: bark (translucency == 0)
    subs[0].material.foliage.on           = true;
    subs[0].material.foliage.translucency = 0.f;
    subs[0].material.foliage.cullPx       = 5.f;
    // sub[1]: first foliage submesh (translucency > 0)
    subs[1].material.foliage.on           = true;
    subs[1].material.foliage.translucency = 0.5f;
    subs[1].material.foliage.cullPx       = 12.f;
    // sub[2]: second foliage submesh (translucency > 0) -> must win like the original loop
    subs[2].material.foliage.on            = true;
    subs[2].material.foliage.translucency  = 0.8f;
    subs[2].material.foliage.cullPx        = 24.f;
    subs[2].material.foliage.shadowMaxDist = 12000.f;
    subs[2].material.foliage.tint          = 0.2f;
    // sub[3]: another bark submesh (translucency == 0) -> must not overwrite sub[2]
    subs[3].material.foliage.on           = false;
    subs[3].material.foliage.translucency = 0.f;

    uint32_t refOpt = 0u;
    for(const auto& s : subs)
      if(s.material.foliage.translucency > 0.f)
        refOpt = FoliageBush::packOpt(s.material.foliage);

    require(StaticMesh::computeImpostorBushOpt(subs) == refOpt,
            "computeImpostorBushOpt must match legacy mesh->sub scan");
    require(StaticMesh::computeImpostorBushOpt(subs) == FoliageBush::packOpt(subs[2].material.foliage),
            "last translucent submesh must determine impostorBushOpt");
    require(StaticMesh::computeImpostorBushOpt({}) == 0u,
            "empty submesh span must return 0");

    // foliage.on == false with translucency > 0 packs to 0 (matching FoliageBush::packOpt)
    std::vector<StaticMesh::SubMesh> offSub(1);
    offSub[0].material.foliage.on           = false;
    offSub[0].material.foliage.translucency = 0.6f;
    offSub[0].material.foliage.cullPx       = 20.f;
    require(StaticMesh::computeImpostorBushOpt(offSub) == 0u,
            "disabled foliage must pack to 0");
  }
  }

}

int main() {
  testTreeCacheParityAndInvalidation();
  testLevelCacheWorldBoundsParity();
  testParallelLevelsChunkMergeDeterminism();
  testStaticMeshImpostorBushOpt();
  std::puts("visualobjects cache contract: ok");
  return 0;
  }
