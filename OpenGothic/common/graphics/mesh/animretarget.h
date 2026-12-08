#pragma once

#include "asset/modeltypes.h"
#include "gltfskin.h"
#include "skeletonprofile.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>

struct GltfAnimationLibrary final {
  asset::ModelHierarchy              hierarchy;
  SkeletonProfile                    profile;
  std::vector<asset::MdsAnimation>   headers;
  std::vector<asset::ModelAnimation> clips;
  bool                               overrideClips = false;
  std::vector<bool>                  clipReplace;
  };

namespace AnimRetarget {

// Switchable via OPENGOTHIC_ANIM_RETARGET=0 (default: enabled).
bool enabled();
void setEnabled(bool e);

// Load a shared animation library from either:
//  - compact JSON format v1 (e.g. assets/engine-core/animations/humanoid_base.json), or
//  - standard glTF 2.0 binary (.glb, with or without mesh/skin).
GltfAnimationLibrary loadLibraryJson(const std::filesystem::path& path);
GltfAnimationLibrary loadLibraryGlb(const std::filesystem::path& path);
GltfAnimationLibrary loadLibrary(const std::filesystem::path& path);

SkeletonProfile detectProfileForHierarchy(const asset::ModelHierarchy& hierarchy);

// Proportionally scales all .MDS frame events & combat hit/combo/parry windows from `oldFrames`
// onto `[0, newFrames - 1]` (`newFrames / oldFrames`) while preserving `layer`, `flags`, and `next`.
void scaleMdsEventsForClip(asset::MdsAnimation& hdr, uint32_t oldFrames, uint32_t newFrames, float newFps);

// Retargets a single baked clip from `src` onto `dstHierarchy` using `BoneRole` correspondence,
// world-space bind-relative rotation deltas, rest-pose limb alignment (T-pose <-> A-pose),
// and pelvis/root height scaling. Returns std::nullopt when no roles can be mapped.
std::optional<asset::ModelAnimation> retargetClip(const GltfAnimationLibrary& src,
                                                  size_t clipIndex,
                                                  const asset::ModelHierarchy& dstHierarchy,
                                                  const SkeletonProfile& dstProfile);

// Merges clips from `library` into `targetModel` via `retargetClip`.
// Existing embedded clips take precedence unless `replaceExisting`, `library.overrideClips`,
// or per-clip `library.clipReplace[i]` is true; a synthesized 1-frame bind-pose placeholder `S_RUN`
// (`targetModel.synthesizedIdleOnly`) is replaced when `library` supplies a real `S_RUN` (or `IDLE`).
// Returns the number of clips added/replaced.
size_t mergeLibrary(GltfSkinnedModel& targetModel,
                    const GltfAnimationLibrary& library,
                    bool replaceExisting = false);

} // namespace AnimRetarget
