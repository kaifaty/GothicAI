// Contract of analytical distance intervals for VisualObjects::preFrameUpdateLevels (graphics/meshlevelinterval.h)
// and ObjectEntries::Level (graphics/objectentries.h). The interval [loSq, hiSq) must hold the exact discrete visual,
// shadow, canopy, and non-active band selection everywhere inside it against StaticMesh::pickLevel,
// MeshLevels::pickShadow, MeshLevels::shadowUsesVisual, MeshLevels::canopyUsesVertexNormal,
// TreeBough::impostorJointWeight, and TreeLevelBand; a frame cache built on the intervals must match uncached
// evaluation on still, walking, and teleporting cameras, skip >95% of evaluations on walking trajectories, and
// invalidate cleanly on scene or object changes. Pure CPU, no graphics device or game data.
#include "graphics/drawclusters.h"
#include "graphics/foliagetree.h"
#include "graphics/hizoccluders.h"
#include "graphics/mesh/submesh/staticmesh.h"
#include "graphics/meshlevelinterval.h"
#include "graphics/meshlevels.h"
#include "graphics/objectentries.h"
#include "graphics/treeboughasset.h"
#include "graphics/treelevelband.h"
#include "resourcetypes.h"

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <random>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const char* what, float a = 0.f, float b = 0.f, float c = 0.f, float d = 0.f) {
  if(!ok) {
    ++failures;
    std::printf("FAIL %s a=%.6g b=%.6g c=%.6g d=%.6g\n", what, double(a), double(b), double(c), double(d));
    }
  }

struct SceneConfig {
  float py           = 1.5f;
  int   resY         = 1080;
  float cardScale    = 1.f;
  float nearPx       = MeshLevels::ShadowNearDefaultPx;
  bool  shadowLevels = true;
  bool  fullShadows  = false;
  bool  vsmStats     = false;
  bool  materialMaps = true;

  bool operator==(const SceneConfig&) const = default;
  };

struct ObjConfig {
  bool staticInstance = true;
  bool canImpostor    = false;
  bool bandCluster    = false;
  bool boughCrown     = false;
  bool isTreeMat      = false;
  bool isGhost        = false;
  bool hasNormal      = false;
  bool alphaTest      = false;
  bool hasL4Sun       = false;
  };

struct ObjState {
  MeshLevels::Selection level;
  uint8_t               shadowLevel  = 0;
  bool                  shadowCoarse = false;
  uint32_t              joint        = 0;
  uint32_t              bandWord     = 0;
  uint32_t              sunFlags     = 0;

  bool operator==(const ObjState&) const = default;
  };

struct EvalResult {
  ObjState state;
  float    height           = 0.f;
  float    bandShadowHeight = 0.f;
  };

StaticMesh makeTestMesh(const std::vector<float>& levelPx, float impostorPx, bool hasTreeBough,
                        bool isTreeMat, bool alphaTest) {
  Material mat;
  mat.alpha = alphaTest ? Material::AlphaTest : Material::Solid;
  if(isTreeMat) {
    mat.foliage.on     = true;
    mat.foliage.anchor = FoliageWind::AnchorTree;
    }

  std::vector<ResourceTypes::Vertex> verts = {
    {{0.f,   0.f,   0.f}, {0.f, 0.f, 1.f}, {0.f, 0.f}, 0xffffffffu},
    {{100.f, 0.f,   0.f}, {0.f, 0.f, 1.f}, {1.f, 0.f}, 0xffffffffu},
    {{0.f,   100.f, 0.f}, {0.f, 0.f, 1.f}, {0.f, 1.f}, 0xffffffffu},
    };
  StaticMesh mesh(mat, std::move(verts), {0u, 1u, 2u});
  mesh.impostor.px = impostorPx;
  mesh.levels.resize(levelPx.size());
  for(size_t i = 0; i < levelPx.size(); ++i)
    mesh.levels[i].px = levelPx[i];
  if(hasTreeBough) {
    mesh.treeBough = std::make_unique<TreeBough::Asset>();
    mesh.treeBough->sourceSub = 0u;
    }
  return mesh;
  }

MeshLevelInterval::Params buildParams(const StaticMesh& mesh, const SceneConfig& sc, const ObjConfig& oc,
                                        float atHeight) {
  const bool cut       = oc.staticInstance && bool(mesh.treeBough) && oc.boughCrown;
  const float cutL2Px  = (cut && mesh.levels.size() > 1) ? mesh.levels[1].px : 0.f;
  const bool checkCanopy = oc.staticInstance && sc.materialMaps &&
                           HiZOccluders::canopy(mesh.sub[0].material.foliage, oc.alphaTest) &&
                           (cut || oc.hasNormal);

  MeshLevelInterval::Params mp;
  mp.atHeight     = atHeight;
  mp.py           = sc.py;
  mp.resY         = sc.resY;
  mp.cardScale    = sc.cardScale;
  mp.nearPx       = sc.nearPx;
  mp.impostorPx   = mesh.impostor.px;
  mp.cutL2Px      = cutL2Px;
  mp.levelCount   = mesh.levels.size();
  for(size_t i = 0; i < std::min(mesh.levels.size(), MeshLevels::MaxLevels); ++i)
    mp.levelPx[i] = mesh.levels[i].px;
  mp.canImpostor  = oc.canImpostor;
  mp.treeBough    = bool(mesh.treeBough);
  mp.bandCluster  = oc.bandCluster;
  mp.boughCrown   = cut;
  mp.isTree       = !oc.isGhost && FoliageTree::isTree(mesh.sub[0].material.foliage);
  mp.isGhost      = oc.isGhost;
  mp.shadowLevels = sc.shadowLevels;
  mp.fullShadows  = sc.fullShadows;
  mp.vsmStats     = sc.vsmStats;
  mp.checkCanopy  = checkCanopy;
  return mp;
  }

MeshLevelInterval::State toIntervalState(const ObjState& s) {
  MeshLevelInterval::State ms;
  ms.level        = s.level;
  ms.shadowLevel  = s.shadowLevel;
  ms.shadowCoarse = s.shadowCoarse;
  ms.joint        = s.joint;
  ms.bandWord     = s.bandWord;
  return ms;
  }

// Uncached reference evaluation mirroring VisualObjects::pickObjectLevel + updateLevelBand + canopyUsesVertexNormal.
EvalResult evalFull(const StaticMesh& mesh, const SceneConfig& sc, const ObjConfig& oc, float atHeight,
                    float distance, const ObjState& prev) {
  EvalResult out;
  const float height = MeshLevels::screenHeight(atHeight, distance, sc.py, sc.resY);
  out.height = height;

  MeshLevels::Selection level;
  uint32_t joint = 0u;
  if(oc.canImpostor && mesh.treeBough) {
    const float weight = TreeBough::impostorJointWeight(mesh.impostor.px * sc.cardScale, height);
    joint = TreeBough::impostorJointFade(weight);
    level = mesh.pickLevel(prev.level.stage, weight == 1.f ? 0.f : height, weight == 1.f, sc.cardScale);
    } else {
    level = mesh.pickLevel(prev.level.stage, height, oc.canImpostor, sc.cardScale);
    }

  uint8_t shadowLevel  = level.glb;
  bool    shadowCoarse = false;
  const bool scale = FoliageTree::isTree(mesh.sub[0].material.foliage);
  if(!oc.isGhost && scale) {
    const float   shadowHeight = MeshLevels::screenHeight(atHeight, distance, sc.py, 1080);
    const bool    boughCrown   = oc.staticInstance && bool(mesh.treeBough) && oc.boughCrown;
    const uint8_t shadowNear   = (boughCrown && sc.shadowLevels) ? uint8_t(0) : level.glb;
    const uint8_t previousNear = (boughCrown && sc.shadowLevels) ? uint8_t(0) : prev.level.glb;
    const bool    wasSeparate  = (prev.shadowLevel != previousNear);
    shadowLevel = sc.fullShadows
                    ? uint8_t(0)
                    : MeshLevels::pickShadow(mesh.levels.size(), prev.shadowLevel, wasSeparate,
                                             shadowHeight, shadowNear, sc.shadowLevels, sc.nearPx);
    if(sc.vsmStats)
      shadowCoarse = sc.shadowLevels && !MeshLevels::shadowUsesVisual(shadowHeight, wasSeparate, sc.nearPx);
    }

  uint32_t bandWord = 0u;
  uint32_t sunFlags = 0u;
  if(oc.bandCluster) {
    const float bandShadowHeight = height * 1080.f / float(sc.resY);
    out.bandShadowHeight = bandShadowHeight;
    const size_t count   = std::min(mesh.levels.size(), MeshLevels::MaxLevels);
    TreeLevelBand::Pick mainPick, shadowPick;
    if(!oc.isGhost && !level.impostor()) {
      float px[MeshLevels::MaxLevels] = {};
      for(size_t i = 0; i < count; ++i)
        px[i] = mesh.levels[i].px;
      mainPick = TreeLevelBand::main(px, count, height);
      level    = {mainPick.fine, mainPick.fine};
      if(scale && sc.fullShadows)
        shadowPick = {};
      else if(scale && sc.shadowLevels)
        shadowPick = TreeLevelBand::shadow(count, bandShadowHeight, oc.boughCrown ? uint8_t(0) : mainPick.fine);
      else
        shadowPick = mainPick;
      if(sc.shadowLevels && !sc.fullShadows && oc.hasL4Sun) {
        sunFlags = DrawClusters::ShadowSunLod;
        if(oc.boughCrown && scale)
          sunFlags |= uint32_t(TreeLevelBand::midSun(shadowPick, false)) << DrawClusters::ShadowMidSunShift;
        }
      shadowLevel = shadowPick.fine;
      if(sc.vsmStats)
        shadowCoarse = scale && sc.shadowLevels && shadowPick.fine != (oc.boughCrown ? uint8_t(0) : mainPick.fine);
      if(oc.boughCrown)
        mainPick = {mainPick.fine, mainPick.fine, 0.f};
      }
    bandWord = TreeLevelBand::word(mainPick, shadowPick, false);
    }

  const bool  cut         = oc.staticInstance && bool(mesh.treeBough) && oc.boughCrown;
  const float cutL2Px     = (cut && mesh.levels.size() > 1) ? mesh.levels[1].px : 0.f;
  const bool  checkCanopy = oc.staticInstance && sc.materialMaps &&
                            HiZOccluders::canopy(mesh.sub[0].material.foliage, oc.alphaTest) &&
                            (cut || oc.hasNormal);
  if(checkCanopy && !level.impostor() && MeshLevels::canopyUsesVertexNormal(level.glb, height, cutL2Px))
    joint |= MeshLevels::CanopyVertexNormal;

  out.state = {level, shadowLevel, shadowCoarse, joint, bandWord, sunFlags};
  return out;
  }

ObjState replayBand(const StaticMesh& mesh, const SceneConfig& sc, const ObjConfig& oc,
                    float lodHeight, float lodShadowHeight, const ObjState& prev) {
  ObjState out = prev;
  if(!oc.bandCluster)
    return out;
  const size_t count = std::min(mesh.levels.size(), MeshLevels::MaxLevels);
  const bool   scale = FoliageTree::isTree(mesh.sub[0].material.foliage);
  TreeLevelBand::Pick mainPick, shadowPick;
  if(!oc.isGhost && !out.level.impostor()) {
    float px[MeshLevels::MaxLevels] = {};
    for(size_t i = 0; i < count; ++i)
      px[i] = mesh.levels[i].px;
    mainPick  = TreeLevelBand::main(px, count, lodHeight);
    out.level = {mainPick.fine, mainPick.fine};
    if(scale && sc.fullShadows)
      shadowPick = {};
    else if(scale && sc.shadowLevels)
      shadowPick = TreeLevelBand::shadow(count, lodShadowHeight, oc.boughCrown ? uint8_t(0) : mainPick.fine);
    else
      shadowPick = mainPick;
    out.sunFlags = 0u;
    if(sc.shadowLevels && !sc.fullShadows && oc.hasL4Sun) {
      out.sunFlags = DrawClusters::ShadowSunLod;
      if(oc.boughCrown && scale)
        out.sunFlags |= uint32_t(TreeLevelBand::midSun(shadowPick, false)) << DrawClusters::ShadowMidSunShift;
      }
    out.shadowLevel = shadowPick.fine;
    if(sc.vsmStats)
      out.shadowCoarse = scale && sc.shadowLevels && shadowPick.fine != (oc.boughCrown ? uint8_t(0) : mainPick.fine);
    if(oc.boughCrown)
      mainPick = {mainPick.fine, mainPick.fine, 0.f};
    } else {
    out.sunFlags = 0u;
    }
  out.bandWord = TreeLevelBand::word(mainPick, shadowPick, false);
  return out;
  }

// Inside [loSq, hiSq) every discrete selection holds against uncached evaluation; the anchor sits inside (except 1-frame settling).
void testConstancy(std::mt19937& rng) {
  std::uniform_int_distribution<int>    coin(0, 1);
  std::uniform_int_distribution<int>    levelCountD(0, int(MeshLevels::MaxLevels));
  std::uniform_int_distribution<int>    resYIdxD(0, 4);
  std::uniform_int_distribution<int>    cardIdxD(0, 2);
  std::uniform_real_distribution<float> pyD(0.8f, 3.0f);
  std::uniform_real_distribution<float> nearD(400.f, 1200.f);
  std::uniform_real_distribution<float> impD(12.f, 120.f);
  std::uniform_real_distribution<float> atHeightD(60.f, 4000.f);
  std::uniform_real_distribution<float> distD(0.f, 200000.f);
  std::uniform_real_distribution<float> pxD(10.f, 650.f);
  std::uniform_real_distribution<float> edgePxD(-50.f, 650.f);
  constexpr int   resYs[5]      = {480, 720, 1080, 1440, 2160};
  constexpr float cardScales[3] = {0.5f, 0.75f, 1.f};

  for(int trial = 0; trial < 5000; ++trial) {
    SceneConfig sc;
    sc.py           = pyD(rng);
    sc.resY         = resYs[resYIdxD(rng)];
    sc.cardScale    = cardScales[cardIdxD(rng)];
    sc.nearPx       = nearD(rng);
    sc.shadowLevels = coin(rng) != 0;
    sc.fullShadows  = coin(rng) != 0;
    sc.vsmStats     = coin(rng) != 0;
    sc.materialMaps = coin(rng) != 0;

    const size_t levelCount = size_t(levelCountD(rng));
    const bool   hasBough   = coin(rng) != 0;
    const float  impPx      = coin(rng) != 0 ? impD(rng) : 0.f;

    ObjConfig oc;
    oc.staticInstance = coin(rng) != 0 || hasBough;
    oc.isTreeMat      = coin(rng) != 0;
    oc.isGhost        = coin(rng) != 0;
    oc.alphaTest      = coin(rng) != 0;
    oc.hasNormal      = coin(rng) != 0;
    oc.canImpostor    = impPx > 0.f && coin(rng) != 0;
    oc.bandCluster    = oc.staticInstance && hasBough && levelCount > 0u && impPx > 0.f && coin(rng) != 0;
    oc.boughCrown     = oc.staticInstance && hasBough && coin(rng) != 0;
    oc.hasL4Sun       = oc.bandCluster && levelCount == MeshLevels::MaxLevels && coin(rng) != 0;

    std::vector<float> levels(levelCount);
    const bool nonMonotonic = (trial % 4 == 0);
    if(!nonMonotonic) {
      float cur = 700.f;
      for(size_t i = 0; i < levelCount; ++i) {
        std::uniform_real_distribution<float> stepD(cur * 0.35f, cur * 0.72f);
        cur       = std::max(stepD(rng), impPx + 5.f);
        levels[i] = cur;
        }
      } else {
      for(size_t i = 0; i < levelCount; ++i)
        levels[i] = (!oc.bandCluster && trial % 8 == 0) ? edgePxD(rng) : pxD(rng);
      }

    const StaticMesh mesh     = makeTestMesh(levels, impPx, hasBough, oc.isTreeMat, oc.alphaTest);
    const float      atHeight = atHeightD(rng);
    float d0 = distD(rng);
    if(trial % 25 == 0)
      d0 = 0.f;
    else if(trial % 25 == 1)
      d0 = 0.5f;

    ObjState prev;
    const uint8_t maxStage = uint8_t(levelCount + size_t(oc.canImpostor && impPx > 0.f));
    if(maxStage > 0u) {
      std::uniform_int_distribution<int> stD(0, int(maxStage));
      prev.level.stage = uint8_t(stD(rng));
      prev.level.glb   = uint8_t(std::min<size_t>(prev.level.stage, levelCount));
      }
    if(levelCount > 0u) {
      std::uniform_int_distribution<int> shD(0, int(levelCount));
      prev.shadowLevel = uint8_t(shD(rng));
      }

    const auto params = buildParams(mesh, sc, oc, atHeight);
    EvalResult r0     = evalFull(mesh, sc, oc, atHeight, d0, prev);
    float      d0Sq   = d0 * d0;
    auto       iv     = MeshLevelInterval::of(params, toIntervalState(r0.state), d0Sq);

    if(iv.empty()) {
      const EvalResult rNext = evalFull(mesh, sc, oc, atHeight, d0, r0.state);
      const bool settling = !oc.bandCluster && !oc.isGhost && oc.isTreeMat && sc.shadowLevels && sc.vsmStats &&
                            (rNext.state.shadowCoarse != r0.state.shadowCoarse);
      bool hasNonPosPx = false;
      for(float px : levels)
        hasNonPosPx |= (px <= 0.f);
      const bool degBand = oc.bandCluster && !oc.isGhost && !r0.state.level.impostor() &&
                           r0.height == 0.f && hasNonPosPx;
      check(settling || degBand, "unexpected empty interval in constancy", atHeight, d0, r0.height, float(trial));
      if(settling) {
        r0 = rNext;
        iv = MeshLevelInterval::of(params, toIntervalState(r0.state), d0Sq);
        check(iv.contains(d0Sq), "settled anchor inside", atHeight, d0, iv.loSq, iv.hiSq);
        } else {
        continue;
        }
      } else {
      check(iv.contains(d0Sq), "anchor inside", atHeight, d0, iv.loSq, iv.hiSq);
      }

    auto verifySq = [&](float sq) {
      if(!iv.contains(sq))
        return;
      const EvalResult rCheck = evalFull(mesh, sc, oc, atHeight, std::sqrt(sq), r0.state);
      check(rCheck.state == r0.state, "state inside interval", atHeight, d0, std::sqrt(sq), float(trial));
      };

    verifySq(iv.loSq);
    verifySq(d0Sq);
    if(std::isfinite(iv.hiSq)) {
      verifySq(std::nextafter(iv.hiSq, 0.f));
      const double span = double(iv.hiSq) - double(iv.loSq);
      for(int k = 0; k <= 64; ++k) {
        const double t  = double(k) / 64.0;
        const float  sq = float(double(iv.loSq) + t * span);
        verifySq(sq);
        }
      } else {
      const double span = double(std::max(d0Sq * 16.f, 1e12f)) - double(iv.loSq);
      for(int k = 0; k <= 64; ++k) {
        const double t  = double(k) / 64.0;
        const float  sq = float(double(iv.loSq) + t * span);
        verifySq(sq);
        }
      }
    }
  }

Tempest::Matrix4x4 makePlace(const Tempest::Vec3& p, float yawDeg, float scale) {
  Tempest::Matrix4x4 m;
  m.identity();
  m.translate(p.x, p.y, p.z);
  m.rotateOY(yawDeg);
  m.scale(scale, scale, scale);
  return m;
  }

// Frame cache on intervals vs uncached evaluation across still, walking (30 cm/frame), and teleporting cameras,
// plus band sweeps, scene-input changes, and object/entries invalidations.
void testCachePaths(std::mt19937& rng) {
  std::uniform_int_distribution<int>    coin(0, 1);
  std::uniform_int_distribution<int>    levelCountD(0, int(MeshLevels::MaxLevels));
  std::uniform_real_distribution<float> posD(-50000.f, 50000.f);
  std::uniform_real_distribution<float> yD(-1000.f, 1000.f);
  std::uniform_real_distribution<float> yawD(-180.f, 180.f);
  std::uniform_real_distribution<float> scaleD(0.5f, 2.5f);
  std::uniform_real_distribution<float> pyD(1.0f, 2.5f);
  std::uniform_real_distribution<float> impD(18.f, 80.f);
  constexpr int   resYs[3]      = {720, 1080, 1440};
  constexpr float cardScales[2] = {0.75f, 1.f};

  uint64_t walkAllHits        = 0;
  uint64_t walkAllTotal       = 0;
  uint64_t walkNonBandHits    = 0;
  uint64_t walkNonBandTotal   = 0;

  constexpr int NumObjects = 240;
  for(int idx = 0; idx < NumObjects; ++idx) {
    SceneConfig sc;
    sc.py           = pyD(rng);
    sc.resY         = resYs[idx % 3];
    sc.cardScale    = cardScales[idx % 2];
    sc.nearPx       = (idx % 4 == 0) ? 600.f : MeshLevels::ShadowNearDefaultPx;
    sc.shadowLevels = (idx % 5) != 0;
    sc.fullShadows  = (idx % 9) == 0;
    sc.vsmStats     = (idx % 3) != 0;
    sc.materialMaps = (idx % 7) != 0;

    const size_t levelCount = size_t(levelCountD(rng));
    const bool   hasBough   = (idx % 2) == 0;
    const float  impPx      = (idx % 3 != 0) ? impD(rng) : 0.f;

    ObjConfig oc;
    oc.staticInstance = true;
    oc.isTreeMat      = hasBough || coin(rng) != 0;
    oc.isGhost        = (idx % 17) == 0;
    oc.alphaTest      = oc.isTreeMat || coin(rng) != 0;
    oc.hasNormal      = coin(rng) != 0;
    oc.canImpostor    = impPx > 0.f && (idx % 4 != 0);
    oc.bandCluster    = hasBough && levelCount > 0u && impPx > 0.f && (idx % 4 == 0);
    oc.boughCrown     = hasBough && (idx % 3 != 0);
    oc.hasL4Sun       = oc.bandCluster && levelCount == MeshLevels::MaxLevels && coin(rng) != 0;

    std::vector<float> levels(levelCount);
    float cur = 520.f;
    for(size_t i = 0; i < levelCount; ++i) {
      cur       = std::max(cur * 0.5f, impPx + 10.f);
      levels[i] = cur;
      }

    const StaticMesh mesh = makeTestMesh(levels, impPx, hasBough, oc.isTreeMat, oc.alphaTest);
    const Tempest::Vec3 worldPos(posD(rng), yD(rng), posD(rng));
    const Tempest::Matrix4x4 place = makePlace(worldPos, yawD(rng), scaleD(rng));
    const uint32_t posStamp = 1u;

    ObjectEntries::Level entry;
    ObjectEntries::Level refEntry;
    refEntry.refresh(place, mesh.bbox.bbox, posStamp);

    ObjState cachedState;
    ObjState fullState;
    uint64_t lodKey          = 0u;
    float    lodLoSq         = 1.f;
    float    lodHiSq         = 0.f;
    float    lodHeight       = 0.f;
    float    lodShadowHeight = 0.f;

    const uint32_t sceneKey = 1u;
    const uint64_t key      = (uint64_t(sceneKey) << 32) | posStamp;
    const int      kind     = idx % 3; // 0: still, 1: walking, 2: teleporting

    long recomputes  = 0;
    bool iv0Empty    = false;

    for(int frame = 0; frame < 600; ++frame) {
      Tempest::Vec3 cam;
      if(kind == 0)
        cam = {0.f, 0.f, 0.f};
      else if(kind == 1)
        cam = {float(frame) * 30.f, 0.f, 0.f};
      else
        cam = (frame % 120 == 0) ? Tempest::Vec3(posD(rng), 0.f, posD(rng))
                                 : Tempest::Vec3(float(frame % 120) * 30.f, 0.f, 0.f);

      const float fullDist = (refEntry.middle - cam).length();
      fullState = evalFull(mesh, sc, oc, refEntry.height, fullDist, fullState).state;

      ObjState got;
      const bool hit = (lodKey == key) && entry.holds(cam);
      if(hit) {
        if(oc.bandCluster)
          got = replayBand(mesh, sc, oc, lodHeight, lodShadowHeight, cachedState);
        else
          got = cachedState;
        if(kind == 1) {
          ++walkAllHits;
          if(!oc.bandCluster)
            ++walkNonBandHits;
          }
        } else {
        ++recomputes;
        entry.refresh(place, mesh.bbox.bbox, posStamp);
        const float      d0Sq   = (entry.middle - cam).quadLength();
        const EvalResult res    = evalFull(mesh, sc, oc, entry.height, std::sqrt(d0Sq), cachedState);
        const auto       params = buildParams(mesh, sc, oc, entry.height);
        const auto       iv     = MeshLevelInterval::of(params, toIntervalState(res.state), d0Sq);
        if(frame == 0)
          iv0Empty = iv.empty();
        cachedState     = res.state;
        lodLoSq         = iv.loSq;
        lodHiSq         = iv.hiSq;
        lodKey          = key;
        lodHeight       = res.height;
        lodShadowHeight = res.bandShadowHeight;
        entry.setInterval(lodLoSq, lodHiSq);
        got = res.state;
        }
      if(kind == 1) {
        ++walkAllTotal;
        if(!oc.bandCluster)
          ++walkNonBandTotal;
        }
      check(got == fullState, "cache path parity", float(idx), float(frame), float(kind), float(oc.bandCluster));
      }

    if(kind == 0)
      check(iv0Empty ? (recomputes == 2) : (recomputes == 1), "still camera evaluates once", float(idx),
            float(recomputes), float(iv0Empty), float(sc.fullShadows));
    }

  check(walkNonBandTotal > 0u && double(walkNonBandHits) / double(walkNonBandTotal) > 0.95,
        "walking non-band skip rate > 95%", float(walkNonBandHits), float(walkNonBandTotal));
  check(walkAllTotal > 0u && double(walkAllHits) / double(walkAllTotal) > 0.95,
        "walking overall skip rate > 95%", float(walkAllHits), float(walkAllTotal));

  // Explicit bandCluster walking trajectory sweeping across all GLB & shadow bands and impostor joint fade.
  {
    const SceneConfig sc {1.5f, 1080, 1.f, MeshLevels::ShadowNearDefaultPx, true, false, true, true};
    const ObjConfig   oc {true, true, true, true, true, false, true, true, true};
    const StaticMesh  mesh = makeTestMesh({400.f, 200.f, 100.f, 50.f}, 25.f, true, true, true);
    const Tempest::Matrix4x4 place = makePlace({0.f, 0.f, 0.f}, 0.f, 10.f);
    ObjectEntries::Level entry;
    entry.refresh(place, mesh.bbox.bbox, 1u);
    ObjState cachedState, fullState;
    float lodHeight = 0.f, lodShadowHeight = 0.f;
    for(int frame = 0; frame < 600; ++frame) {
      const Tempest::Vec3 cam(float(frame) * 30.f + 500.f, entry.middle.y, entry.middle.z);
      fullState = evalFull(mesh, sc, oc, entry.height, (entry.middle - cam).length(), fullState).state;
      ObjState got;
      if(entry.holds(cam)) {
        got = replayBand(mesh, sc, oc, lodHeight, lodShadowHeight, cachedState);
        } else {
        const float d0Sq = (entry.middle - cam).quadLength();
        const auto  res  = evalFull(mesh, sc, oc, entry.height, std::sqrt(d0Sq), cachedState);
        const auto  iv   = MeshLevelInterval::of(buildParams(mesh, sc, oc, entry.height),
                                                 toIntervalState(res.state), d0Sq);
        cachedState     = res.state;
        lodHeight       = res.height;
        lodShadowHeight = res.bandShadowHeight;
        entry.setInterval(iv.loSq, iv.hiSq);
        got = res.state;
        }
      check(got == fullState, "bandCluster sweep parity", float(frame), lodHeight);
      }
  }

  // Scene-input changes and object invalidations (transform, ghost, deform, levelsIdsDirty restore).
  {
    SceneConfig sc {1.5f, 1080, 1.f, 800.f, true, false, true, true};
    ObjConfig   oc {true, true, false, true, true, false, true, true, false};
    const StaticMesh mesh = makeTestMesh({400.f, 200.f, 100.f, 50.f}, 25.f, true, true, true);
    Tempest::Matrix4x4 place = makePlace({0.f, 0.f, 0.f}, 0.f, 10.f);
    uint32_t posStamp = 1u;
    ObjectEntries::Level entry;
    entry.refresh(place, mesh.bbox.bbox, posStamp);

    const Tempest::Vec3 cam(5000.f, entry.middle.y, entry.middle.z);
    ObjState cachedState;
    uint32_t sceneKey = 1u;
    SceneConfig prevSc = sc;
    uint64_t lodKey = 0u;
    float lodLoSq = 1.f, lodHiSq = 0.f;

    auto stepFrame = [&](const SceneConfig& curSc, uint32_t deformCount, bool ghost) -> bool {
      oc.isGhost = ghost;
      const bool sceneChanged = !(curSc == prevSc);
      if(sceneChanged) {
        ++sceneKey;
        prevSc = curSc;
        entry.invalidateInterval();
        }
      const bool cacheable = (deformCount == 0u) && curSc.py != 0.f && curSc.resY > 0;
      const uint64_t key = (uint64_t(sceneKey) << 32) | posStamp;
      if(cacheable && lodKey == key && entry.holds(cam))
        return true; // hit
      entry.refresh(place, mesh.bbox.bbox, posStamp);
      const float d0Sq = (entry.middle - cam).quadLength();
      const auto  res  = evalFull(mesh, curSc, oc, entry.height, std::sqrt(d0Sq), cachedState);
      cachedState = res.state;
      if(cacheable) {
        const auto iv = MeshLevelInterval::of(buildParams(mesh, curSc, oc, entry.height),
                                              toIntervalState(res.state), d0Sq);
        lodLoSq = iv.loSq;
        lodHiSq = iv.hiSq;
        lodKey  = key;
        entry.setInterval(lodLoSq, lodHiSq);
        } else {
        entry.invalidateInterval();
        lodLoSq = 1.f;
        lodHiSq = 0.f;
        lodKey  = 0u;
        }
      return false; // miss / recomputed
      };

    check(!stepFrame(sc, 0u, false), "initial frame misses");
    check(stepFrame(sc, 0u, false), "identical frame hits");

    auto checkSceneInvalidates = [&](const char* label, auto mutate) {
      SceneConfig next = sc;
      mutate(next);
      check(!stepFrame(next, 0u, false), label);
      check(stepFrame(next, 0u, false), "re-cached after scene change");
      sc = next;
      };
    checkSceneInvalidates("py change invalidates",          [](SceneConfig& s) { s.py = 2.0f; });
    checkSceneInvalidates("resY change invalidates",        [](SceneConfig& s) { s.resY = 720; });
    checkSceneInvalidates("cardScale change invalidates",   [](SceneConfig& s) { s.cardScale = 0.5f; });
    checkSceneInvalidates("nearPx change invalidates",      [](SceneConfig& s) { s.nearPx = 600.f; });
    checkSceneInvalidates("fullShadows change invalidates", [](SceneConfig& s) { s.fullShadows = true; });
    checkSceneInvalidates("vsmStats change invalidates",    [](SceneConfig& s) { s.vsmStats = false; });
    checkSceneInvalidates("shadowLevels change invalidates",[](SceneConfig& s) { s.shadowLevels = false; });

    // Transform change invalidation.
    place = makePlace({2000.f, 0.f, 0.f}, 30.f, 15.f);
    ++posStamp;
    entry.invalidateInterval();
    lodLoSq = 1.f;
    lodHiSq = 0.f;
    check(!stepFrame(sc, 0u, false), "transform change invalidates");
    check(stepFrame(sc, 0u, false), "transform re-cached");

    // Ghost toggle invalidation (setAsGhost resets lodKey = 0 and invalidates interval).
    lodKey = 0u;
    entry.invalidateInterval();
    check(!stepFrame(sc, 0u, true), "ghost toggle invalidates");
    lodKey = 0u;
    entry.invalidateInterval();
    check(!stepFrame(sc, 0u, false), "un-ghost toggle invalidates");

    // Deform toggle invalidation.
    check(!stepFrame(sc, 1u, false), "deform active invalidates");
    check(!stepFrame(sc, 0u, false), "deform cleared re-evaluates");
    check(stepFrame(sc, 0u, false), "deform cleared re-cached");

    // levelsIdsDirty rebuild + lodLoSq/lodHiSq restore without re-evaluating pickObjectLevel.
    entry = ObjectEntries::Level();
    check(!entry.holds(cam), "rebuilt entry starts unmeasured");
    entry.refresh(place, mesh.bbox.bbox, posStamp);
    const float sq = (entry.middle - cam).quadLength();
    const uint64_t key = (uint64_t(sceneKey) << 32) | posStamp;
    check(lodKey == key && sq >= lodLoSq && sq < lodHiSq, "object mirror holds across levelsIds rebuild");
    entry.setInterval(lodLoSq, lodHiSq);
    check(entry.holds(cam), "restored entry holds without pickObjectLevel");
  }
  }

// Degenerate inputs, clamps, NaN/Inf, empty levels, and 1-frame wasSeparate hysteresis settling.
void testDegenerate() {
  const SceneConfig sc {1.5f, 1080, 1.f, 800.f, true, false, true, true};
  const ObjConfig   oc {true, true, false, false, false, false, false, false, false};
  const StaticMesh  mesh = makeTestMesh({400.f, 200.f, 100.f, 50.f}, 25.f, false, false, false);

  // d == 0 and d < 1.f (height clamped at d = 1.f, so loSq == 0.f).
  for(float d0 : {0.f, 0.25f, 0.5f, 0.99f}) {
    const auto res = evalFull(mesh, sc, oc, 1000.f, d0, {});
    const auto iv  = MeshLevelInterval::of(buildParams(mesh, sc, oc, 1000.f),
                                           toIntervalState(res.state), d0 * d0);
    check(!iv.empty() && iv.loSq == 0.f && iv.contains(0.f) && iv.contains(d0 * d0),
          "d < 1.f holds down to 0", d0, iv.loSq, iv.hiSq);
    for(float d : {0.f, 0.1f, 0.5f, 1.f}) {
      if(iv.contains(d * d))
        check(evalFull(mesh, sc, oc, 1000.f, d, res.state).state == res.state, "d <= 1 parity", d0, d);
      }
    }

  // scale == 0 (atHeight == 0 -> kVis == 0): [0, +inf).
  {
    const auto res = evalFull(mesh, sc, oc, 0.f, 500.f, {});
    const auto iv  = MeshLevelInterval::of(buildParams(mesh, sc, oc, 0.f),
                                           toIntervalState(res.state), 500.f * 500.f);
    check(iv.loSq == 0.f && std::isinf(iv.hiSq) && iv.contains(0.f) && iv.contains(1e20f),
          "kVis == 0 holds [0, +inf)", iv.loSq, iv.hiSq);
  }

  // Invalid / non-measurable / NaN / Inf inputs return empty {1, 0}.
  {
    const auto base = buildParams(mesh, sc, oc, 1000.f);
    const auto st   = toIntervalState(evalFull(mesh, sc, oc, 1000.f, 500.f, {}).state);
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float inf  = std::numeric_limits<float>::infinity();

    check(MeshLevelInterval::of(base, st, -1.f).empty(), "negative d0Sq");
    check(MeshLevelInterval::of(base, st, qnan).empty(), "NaN d0Sq");
    check(MeshLevelInterval::of(base, st, inf).empty(),  "Inf d0Sq");

    auto p = base; p.py = 0.f;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "py == 0");
    p = base; p.resY = 0;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "resY == 0");
    p = base; p.resY = -1080;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "resY < 0");
    p = base; p.atHeight = -1.f;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "atHeight < 0");
    p = base; p.atHeight = qnan;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "atHeight NaN");
    p = base; p.py = inf;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "py Inf");
    p = base; p.cardScale = 0.f;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "cardScale <= 0");
    p = base; p.nearPx = -1.f;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "nearPx < 0");
    p = base; p.nearPx = inf;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "nearPx Inf");
    p = base; p.impostorPx = qnan;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "impostorPx NaN");
    p = base; p.cutL2Px = qnan;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "cutL2Px NaN");
    p = base; p.levelPx[0] = qnan;
    check(MeshLevelInterval::of(p, st, 100.f).empty(), "levelPx NaN");
  }

  // impostor.px == 0 vs > 0, and dHiSq == +inf.
  {
    const StaticMesh noImp = makeTestMesh({400.f, 200.f}, 0.f, false, false, false);
    const auto res0 = evalFull(noImp, sc, oc, 1000.f, 50000.f, {});
    check(!res0.state.level.impostor(), "impostor.px == 0 never selects impostor");
    auto badState = toIntervalState(res0.state);
    badState.level = {uint8_t(noImp.levels.size()), uint8_t(noImp.levels.size())};
    badState.level.glb = uint8_t(noImp.levels.size()); // stage == glb is not impostor; test stage > glb:
    badState.level.stage = uint8_t(noImp.levels.size() + 1u);
    check(MeshLevelInterval::of(buildParams(noImp, sc, oc, 1000.f), badState, 100.f).empty(),
          "impostor state without impostorPx returns empty");

    const auto resFar = evalFull(mesh, sc, oc, 1000.f, 100000.f, {});
    check(resFar.state.level.impostor(), "impostor selected far away");
    const auto ivFar = MeshLevelInterval::of(buildParams(mesh, sc, oc, 1000.f),
                                             toIntervalState(resFar.state), 100000.f * 100000.f);
    check(std::isinf(ivFar.hiSq) && ivFar.contains(1e20f), "impostor holds out to +inf");
  }

  // levels.empty() with and without tree shadowLevels + vsmStats.
  {
    const StaticMesh emptyMesh = makeTestMesh({}, 0.f, false, false, false);
    const auto resNonTree = evalFull(emptyMesh, sc, oc, 1000.f, 500.f, {});
    const auto ivNonTree  = MeshLevelInterval::of(buildParams(emptyMesh, sc, oc, 1000.f),
                                                  toIntervalState(resNonTree.state), 500.f * 500.f);
    check(ivNonTree.loSq == 0.f && std::isinf(ivNonTree.hiSq), "empty non-tree holds [0, +inf)");

    const StaticMesh emptyTree = makeTestMesh({}, 0.f, false, true, true);
    const ObjConfig  treeOc {true, false, false, false, true, false, false, true, false};
    const float dNear = 1000.f * 0.5f * 1080.f * sc.py / 900.f; // shadowHeight = 900 px >= 800 px
    const auto  resTNear = evalFull(emptyTree, sc, treeOc, 1000.f, dNear, {});
    const auto  ivTNear  = MeshLevelInterval::of(buildParams(emptyTree, sc, treeOc, 1000.f),
                                                 toIntervalState(resTNear.state), dNear * dNear);
    check(!resTNear.state.shadowCoarse && ivTNear.loSq == 0.f && std::isfinite(ivTNear.hiSq),
          "empty tree with vsmStats splits at nearPx");
  }

  // 1-frame wasSeparate settling edge case right inside [nearPx, nearPx * Hysteresis).
  {
    const ObjConfig  treeOc {true, false, false, false, true, false, false, true, false};
    // atHeight = 1000, py = 1.5, resY = 1080 -> kVis = kSh = 810000. At d = 810000 / 820: height = shHeight = 820 px.
    // Visual level is 0 (< 200? No, 820 >= 400 -> glb = 0). To get glb = 2 while shHeight = 820 px:
    // Use resY = 360 so kVis = 270000, height = 270000 / (810000 / 820) = 273.3 px -> use levels {600, 300}: glb = 2!
    const SceneConfig scSettle {1.5f, 360, 1.f, 800.f, true, false, true, true};
    const StaticMesh  treeLow = makeTestMesh({600.f, 300.f}, 0.f, false, true, true);
    const float       dSettle = 810000.f / 820.f;
    const float       dSq     = dSettle * dSettle;

    // Case A (!fullShadows): prev.level = {2, 2}, prev.shadowLevel = 1 (wasSeparate = true).
    ObjState prevA;
    prevA.level       = {2u, 2u};
    prevA.shadowLevel = 1u;
    const auto rA1 = evalFull(treeLow, scSettle, treeOc, 1000.f, dSettle, prevA);
    check(rA1.state.shadowLevel == 2u && rA1.state.shadowCoarse, "settling frame 1 (!fullShadows)");
    const auto ivA1 = MeshLevelInterval::of(buildParams(treeLow, scSettle, treeOc, 1000.f),
                                            toIntervalState(rA1.state), dSq);
    check(ivA1.empty(), "1-frame settling returns empty interval (!fullShadows)");
    const auto rA2 = evalFull(treeLow, scSettle, treeOc, 1000.f, dSettle, rA1.state);
    check(rA2.state.shadowLevel == 2u && !rA2.state.shadowCoarse, "settling frame 2 (!fullShadows)");
    const auto ivA2 = MeshLevelInterval::of(buildParams(treeLow, scSettle, treeOc, 1000.f),
                                            toIntervalState(rA2.state), dSq);
    check(ivA2.contains(dSq), "settled interval contains anchor (!fullShadows)");

    // Case B (fullShadows): prev.level = {2, 2}, prev.shadowLevel = 2 (wasSeparate = false).
    SceneConfig scFull = scSettle;
    scFull.fullShadows = true;
    ObjState prevB;
    prevB.level       = {2u, 2u};
    prevB.shadowLevel = 2u;
    const auto rB1 = evalFull(treeLow, scFull, treeOc, 1000.f, dSettle, prevB);
    check(rB1.state.shadowLevel == 0u && !rB1.state.shadowCoarse, "settling frame 1 (fullShadows)");
    const auto ivB1 = MeshLevelInterval::of(buildParams(treeLow, scFull, treeOc, 1000.f),
                                            toIntervalState(rB1.state), dSq);
    check(ivB1.empty(), "1-frame settling returns empty interval (fullShadows)");
    const auto rB2 = evalFull(treeLow, scFull, treeOc, 1000.f, dSettle, rB1.state);
    check(rB2.state.shadowLevel == 0u && rB2.state.shadowCoarse, "settling frame 2 (fullShadows)");
    const auto ivB2 = MeshLevelInterval::of(buildParams(treeLow, scFull, treeOc, 1000.f),
                                            toIntervalState(rB2.state), dSq);
    check(ivB2.contains(dSq), "settled interval contains anchor (fullShadows)");
  }
  }

// ObjectEntries::Level: refresh invalidates intervals, same stamp preserves them, holds honors [loSq, hiSq) and horizon.
void testLevelEntries(std::mt19937& rng) {
  std::uniform_real_distribution<float> posD(-40000.f, 40000.f), angleD(-180.f, 180.f),
                                        scaleD(0.4f, 2.5f), halfD(10.f, 900.f);

  check(!ObjectEntries::Level().holds({}), "unmeasured Level holds nowhere");

  for(int i = 0; i < 1000; ++i) {
    const Tempest::Vec3 box[2] = {
      {-halfD(rng), -halfD(rng) * 0.1f, -halfD(rng)},
      { halfD(rng),  halfD(rng),         halfD(rng)}
      };
    const auto m0 = makePlace({posD(rng), posD(rng) * 0.05f, posD(rng)}, angleD(rng), scaleD(rng));
    ObjectEntries::Level at;
    at.refresh(m0, box, 1u);

    Tempest::Vec3 middle = (box[0] + box[1]) * 0.5f;
    m0.project(middle);
    check((at.middle - middle).length() == 0.f, "Level middle");
    const Tempest::Vec3 up(m0.at(1, 0), m0.at(1, 1), m0.at(1, 2));
    check(at.height == (box[1].y - box[0].y) * up.length(), "Level height");

    at.setInterval(100.f, 400.f);
    check(!at.holds(at.middle + Tempest::Vec3(9.f, 0.f, 0.f)), "misses below loSq");
    check(at.holds(at.middle + Tempest::Vec3(11.f, 0.f, 0.f)), "holds inside [loSq, hiSq)");
    check(at.holds(at.middle + Tempest::Vec3(19.f, 0.f, 0.f)), "holds near hiSq");
    check(!at.holds(at.middle + Tempest::Vec3(21.f, 0.f, 0.f)), "misses above hiSq");
    for(const float dx : {10.f, 20.f}) {
      const Tempest::Vec3 cam = at.middle + Tempest::Vec3(dx, 0.f, 0.f);
      const float         sq  = (at.middle - cam).quadLength();
      check(at.holds(cam) == (sq >= 100.f && sq < 400.f), "holds matches actual quadLength");
      }

    // Same posStamp keeps middle, radius, and interval.
    const auto m1 = makePlace({posD(rng), posD(rng) * 0.05f, posD(rng)}, angleD(rng), scaleD(rng));
    at.refresh(m1, box, 1u);
    check((at.middle - middle).length() == 0.f, "same stamp keeps middle");
    check(at.holds(at.middle + Tempest::Vec3(15.f, 0.f, 0.f)), "same stamp keeps interval");

    // New posStamp updates middle and invalidates interval.
    at.refresh(m1, box, 2u);
    check(!at.holds(at.middle + Tempest::Vec3(15.f, 0.f, 0.f)), "new stamp invalidates interval");
    }

  // Exact 1-ULP [loSq, hiSq) boundaries around the origin (no float addition rounding).
  {
    ObjectEntries::Level origin;
    const Tempest::Vec3  box[2] = {{-10.f, -10.f, -10.f}, {10.f, 10.f, 10.f}};
    origin.refresh(makePlace({0.f, 0.f, 0.f}, 0.f, 1.f), box, 1u);
    origin.setInterval(100.f, 400.f);
    check(origin.holds({10.f, 0.f, 0.f}), "origin holds at loSq");
    check(!origin.holds({std::nextafter(10.f, 0.f), 0.f, 0.f}), "origin misses 1 ULP below loSq");
    check(origin.holds({std::nextafter(20.f, 0.f), 0.f, 0.f}), "origin holds 1 ULP below hiSq");
    check(!origin.holds({20.f, 0.f, 0.f}), "origin misses at hiSq");
  }

  // Horizon [0, +inf).
  ObjectEntries::Level horizon;
  const Tempest::Vec3 box[2] = {{-10.f, -10.f, -10.f}, {10.f, 10.f, 10.f}};
  horizon.refresh(makePlace({0.f, 0.f, 0.f}, 0.f, 1.f), box, 1u);
  horizon.setInterval(0.f, std::numeric_limits<float>::infinity());
  check(horizon.holds({0.f, 0.f, 0.f}) && horizon.holds({1e9f, 0.f, 1e9f}), "horizon holds any distance");
  }

} // namespace

int main() {
  std::mt19937 rng(27072026u);
  testConstancy(rng);
  testCachePaths(rng);
  testDegenerate();
  testLevelEntries(rng);
  if(failures == 0)
    std::printf("meshlevel-interval: all checks passed\n");
  else
    std::printf("meshlevel-interval: %d failures\n", failures);
  return failures == 0 ? 0 : 1;
  }
