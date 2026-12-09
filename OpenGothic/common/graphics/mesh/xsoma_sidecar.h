#pragma once

#include "animation.h"
#include "asset/modeltypes.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct GltfAnimationLibrary;
class MotionMatchBank;
class Skeleton;

struct Animation::XsomaClipData final {
  enum class LayerMask : uint8_t { FullBody = 0, UpperBody = 1 };

  std::string                         key;          // "STEM:ANI_NAME"
  std::string                         skeletonName; // e.g. "HUM_RIG_SOMA.MDH"
  LayerMask                           layerMask     = LayerMask::FullBody;
  std::string                         maskRootBone  = "Spine1";
  bool                                loop          = false;
  uint64_t                            blendInMs     = 0;
  uint64_t                            blendOutMs    = 0;
  Animation::AnimData                 timing;       // fpsRate, numFrames, firstFrame, lastFrame, sparse,
                                                    // tr (cumulative root offset vs frame 0, size numFrames-1),
                                                    // moveTr, hasMoveTr, restFrame, events (MdsEventTag),
                                                    // sfx (MdsSoundEffect), gfx (MdsSoundEffectGround),
                                                    // pfx (Animation::MdsParticleEffect), tag (MdsModelTag),
                                                    // mmStartAni (MdsMorphAnimation), defHitEnd, defParFrame, defWindow
  std::vector<uint32_t>               xsomaNodeIndex; // indices into HUM_RIG_SOMA.MDH nodes (NOT HUMANS.MDH!)
  std::vector<asset::AnimationSample> xsomaSamples;   // [timing.numFrames * xsomaNodeIndex.size()]
  };

namespace XsomaSidecar {

// Switchable via OPENGOTHIC_XSOMA_SIDECAR=0 (default: enabled, unless --no-render-rig).
bool enabled();
void setEnabled(bool e);
void resetEnabled();

struct EventOverrides final {
  bool                                      hasOptFrame    = false;
  std::vector<int32_t>                      optFrame;
  bool                                      hasHitEnd      = false;
  std::vector<int32_t>                      hitEnd;
  bool                                      hasParryFrame  = false;
  std::vector<int32_t>                      parryFrame;
  bool                                      hasComboWindow = false;
  std::vector<int32_t>                      comboWindow;
  bool                                      hasSfx         = false;
  std::vector<asset::MdsSoundEffect>        sfx;
  bool                                      hasSfxGround   = false;
  std::vector<asset::MdsSoundEffectGround>  sfxGround;
  bool                                      hasPfx         = false;
  std::vector<asset::MdsParticleEffect>     pfx;
  bool                                      hasPfxStop     = false;
  std::vector<asset::MdsParticleEffectStop> pfxStop;
  bool                                      hasMorph       = false;
  std::vector<asset::MdsMorphAnimation>     morph;
  bool                                      hasTremors     = false;
  std::vector<asset::MdsCameraTremor>       tremors;
  };

struct ManifestClipEntry final {
  std::string                                        key;          // "STEM:ANI_NAME"
  std::string                                        skeletonName; // uppercased, e.g. "HUM_RIG_SOMA.MDH"
  std::filesystem::path                              file;         // resolved path inside <root>/animations/xsoma/
  std::filesystem::path                              xsomaRootDir; // <root>/animations/xsoma
  std::string                                        clip;         // optional source clip name
  std::optional<Animation::XsomaClipData::LayerMask> layerMask;
  std::string                                        maskRootBone      = "Spine1";
  std::optional<float>                               fps;
  std::optional<bool>                                loop;
  std::optional<uint64_t>                            blendInMs;
  std::optional<uint64_t>                            blendOutMs;
  bool                                               rootMotionEnabled = true;
  float                                              rootMotionScale   = 1.f;
  EventOverrides                                     events;
  };

struct ManifestIndex final {
  std::unordered_map<std::string, ManifestClipEntry> clips;
  bool                                               indexed = false;

  void                     clear() { clips.clear(); indexed = false; }
  const ManifestClipEntry* find(std::string_view key) const;
  };

struct LoadCallbacks final {
  std::function<const GltfAnimationLibrary*(const std::filesystem::path&)>     loadAnimLibrary;
  std::function<std::shared_ptr<const MotionMatchBank>(const std::filesystem::path&)> loadMotionBank;
  std::function<const Skeleton*(std::string_view)>                             loadTargetSkeleton;
  };

void scanManifests(const std::vector<std::filesystem::path>& contentRoots,
                   const std::filesystem::path& baseContentRoot,
                   ManifestIndex& outIndex);

std::shared_ptr<const Animation::XsomaClipData> buildClipData(
    const ManifestClipEntry& entry,
    std::string_view stemKey,
    std::string_view aniName,
    const Animation::Sequence& seq,
    const LoadCallbacks& callbacks);

void attachToAnimation(std::string_view animName,
                       Animation& anim,
                       const ManifestIndex& index,
                       const LoadCallbacks& callbacks);

} // namespace XsomaSidecar
