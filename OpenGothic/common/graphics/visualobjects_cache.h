#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "graphics/foliagefadeinterval.h"
#include "graphics/foliagetree.h"
#include "utils/workers.h"

namespace VisualObjectsCache {

// Contiguous per-tree cache entry for VisualObjects::preFrameUpdateTrees().
// Cache hits test (worldCenter - camera).quadLength() against [fadeLoSq, fadeHiSq)
// without sqrt() or Object -> Bucket -> StaticMesh pointer chasing.
struct TreeCacheEntry final {
  uint32_t      id         = 0;
  uint32_t      posStamp   = 0;
  uint32_t      anchorBits = 0;
  Tempest::Vec3 worldCenter;      // tree root in world space: (pos[3][0], pos[3][1], pos[3][2])
  float         worldScale = 0.f; // up vector length: |(pos[1][0], pos[1][1], pos[1][2])|
  float         fadeReach  = 0.f; // FoliageTree::reach(mat.foliage, mesh->bbox.bbox[0], mesh->bbox.bbox[1])
  float         fadePx     = -1.f;
  float         fadeLoSq   = 0.f;
  float         fadeHiSq   = 0.f;
  uint16_t      treeFade   = 0;
  bool          active     = false; // mesh != nullptr && obj.deformCount == 0

  bool matchesFade(float px, const Tempest::Vec3& camera) const {
    if(fadePx != px)
      return false;
    const float distSq = (worldCenter - camera).quadLength();
    return distSq >= fadeLoSq && distSq < fadeHiSq;
    }
  };

struct LevelWorldBounds final {
  Tempest::Vec3 center;
  float         radius = 0.f;
  float         scale  = 0.f;
  float         height = 0.f;

  bool operator==(const LevelWorldBounds&) const = default;
  };

// Contiguous per-object cache entry for VisualObjects::preFrameUpdateLevels().
// Keeps the world bounding sphere, vertical scale and height precomputed across frames
// until membership or obj.posStamp changes.
struct LevelCacheEntry final {
  uint32_t      id          = 0;
  uint32_t      posStamp    = 0;
  Tempest::Vec3 worldCenter;
  float         worldRadius = 0.f;
  float         worldScale  = 0.f;
  float         worldHeight = 0.f;
  bool          hasMesh     = false;
  };

inline void computeTreeCacheGeometry(const Tempest::Matrix4x4& pos,
                                     const FoliageWind::Params& foliage,
                                     const Tempest::Vec3& boxMin,
                                     const Tempest::Vec3& boxMax,
                                     TreeCacheEntry& out) {
  out.worldCenter = Tempest::Vec3(pos.at(3,0), pos.at(3,1), pos.at(3,2));
  out.worldScale  = Tempest::Vec3(pos.at(1,0), pos.at(1,1), pos.at(1,2)).length();
  out.fadeReach   = FoliageTree::reach(foliage, boxMin, boxMax);
  out.anchorBits  = uint32_t(foliage.anchor) << 24;
  }

inline void updateTreeFadeCache(TreeCacheEntry& e, float px, FoliageFadeInterval::Interval iv) {
  const auto sq = FoliageFadeInterval::toSquared(iv);
  e.fadePx   = px;
  e.fadeLoSq = sq.loSq;
  e.fadeHiSq = sq.hiSq;
  }

inline LevelWorldBounds computeLevelWorldBounds(const Tempest::Matrix4x4& pos,
                                                const Tempest::Vec3& boxMin,
                                                const Tempest::Vec3& boxMax) {
  LevelWorldBounds out;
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

// Splits [0, itemCount) into contiguous chunks, evaluates them in parallel via Workers::parallelTasks
// when enabled and large enough, and returns the number of active chunks [0, nChunks) for deterministic
// ordered merging on the caller thread.
template<class ChunkOut, class EvalFn>
inline size_t dispatchChunks(size_t itemCount, size_t chunkSize, bool parallel,
                             std::vector<ChunkOut>& chunks, const EvalFn& evalRange) {
  if(itemCount == 0)
    return 0;
  const bool runParallel = parallel && itemCount >= 256 && !Workers::serialExecution();
  if(runParallel) {
    const size_t step    = std::max<size_t>(chunkSize, 1);
    const size_t nChunks = (itemCount + step - 1) / step;
    if(chunks.size() < nChunks)
      chunks.resize(nChunks);
    Workers::parallelTasks(nChunks, [&](size_t c) {
      const size_t b = c * step;
      const size_t e = std::min(b + step, itemCount);
      evalRange(b, e, chunks[c]);
      });
    return nChunks;
    }
  if(chunks.empty())
    chunks.resize(1);
  evalRange(0, itemCount, chunks[0]);
  return 1;
  }

}
