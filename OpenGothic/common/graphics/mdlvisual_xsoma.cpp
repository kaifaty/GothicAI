#include "mdlvisual.h"
#include "mdlvisual_internal.h"

#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_sidecar.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>

using namespace Tempest;

namespace {

bool ieqAscii(std::string_view a, std::string_view b) {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(std::toupper(static_cast<unsigned char>(a[i])) !=
       std::toupper(static_cast<unsigned char>(b[i])))
      return false;
    }
  return true;
  }

const Animation::Sequence* resolveEffectiveSeq(const Pose::CombatLayer& l) {
  const Animation::Sequence* seq = l.sequence;
  if(seq != nullptr && 0 < l.combination && l.combination <= seq->comb.size()) {
    if(const auto* sx = seq->comb[size_t(l.combination - 1)])
      seq = sx;
    }
  return seq;
  }

bool clipMatchesBoundSkeleton(const Animation::XsomaClipData& clip,
                              const Skeleton* xsomaSkel,
                              bool isDefaultSomaRig) {
  if(xsomaSkel == nullptr)
    return false;
  if(clip.skeletonName.empty())
    return true;
  if(ieqAscii(clip.skeletonName, xsomaSkel->name()))
    return true;
  return isDefaultSomaRig && ieqAscii(clip.skeletonName, "HUM_RIG_SOMA.MDH");
  }

std::string_view coverageClipKey(const Animation::Sequence* seq) {
  if(seq == nullptr)
    return {};
  if(!seq->stemKey.empty())
    return seq->stemKey;
  return seq->name;
  }

bool hasUnmigratedHalt(const Pose& pose, const Skeleton* xsomaSkel, bool isDefaultSomaRig) {
  if(pose.haltWeight() <= 0.f)
    return false;
  const Animation::Sequence* haltSeq = pose.haltSequence();
  if(haltSeq == nullptr)
    return false;
  return haltSeq->xsoma == nullptr || !clipMatchesBoundSkeleton(*haltSeq->xsoma, xsomaSkel, isDefaultSomaRig);
  }

} // namespace

bool MdlVisual::isXsomaRig() const {
  if(bodyRig == nullptr || !groomRig || !groomRig->xsomaPose || !groomRig->xsomaPose->isBound())
    return false;
  const auto* sk = groomRig->xsomaPose->skeleton();
  if(sk == nullptr)
    return false;
  const std::string_view skName = sk->name();
  return ieqAscii(skName, "HUM_RIG_SOMA.MDH") ||
         ieqAscii(skName, "HUM_RIG_SOMA") ||
         ieqAscii(bodyRig->name(), "HUM_RIG_SOMA");
  }

bool MdlVisual::useXsomaSidecars() const {
  return XsomaSidecar::enabled() && isXsomaRig();
  }

const Skeleton* MdlVisual::xsomaSkeleton() const {
  if(groomRig && groomRig->xsomaPose && groomRig->xsomaPose->isBound())
    return groomRig->xsomaPose->skeleton();
  return nullptr;
  }

void MdlVisual::syncXsomaBinding() {
  const bool enabled = useXsomaSidecars();
  if(groomRig) {
    groomRig->hybridOverlayActive = false;
    groomRig->hasCachedLeanInput  = false;
    groomRig->lastXsomaBaseSeq    = nullptr;
    groomRig->lastXsomaBaseOrigin = 0;
    if(groomRig->xsomaPose && !groomRig->xsomaPose->isBound())
      groomRig->rigPaletteValid = false;
    }
  skInst->setUseXsomaSidecars(enabled);
  skInst->setXsomaShadowRig(enabled ? bodyRig : nullptr, enabled ? xsomaSkeleton() : nullptr);
  }

bool MdlVisual::isHybridOverlayActive() const {
  return groomRig && groomRig->hybridOverlayActive && xsomaPose() != nullptr && xsomaPose()->isBound();
  }

bool MdlVisual::usesXsomaTimingFor(const Animation::Sequence* sq) const {
  if(sq == nullptr || sq->xsoma == nullptr || !useXsomaSidecars())
    return false;
  const Skeleton* xsomaSkel   = xsomaSkeleton();
  const bool      defaultSoma = isXsomaRig();
  if(!clipMatchesBoundSkeleton(*sq->xsoma, xsomaSkel, defaultSoma))
    return false;
  if(skInst->aimIk().isActive() || skInst->aimWalk().isActive() ||
     skInst->bowDrawIk().isActive() || skInst->quiverHandIk().weight() > 0.f ||
     skInst->hasRagdollPose() || skInst->isRagdollBlending() ||
     hasUnmigratedHalt(*skInst, xsomaSkel, defaultSoma))
    return false;
  const size_t layerCount = skInst->logicalLayerCount();
  for(size_t i = 0; i < layerCount; ++i) {
    const auto* layerSeq = resolveEffectiveSeq(skInst->logicalLayer(i));
    if(layerSeq == nullptr)
      continue;
    const bool hasValid = layerSeq->xsoma != nullptr &&
                          clipMatchesBoundSkeleton(*layerSeq->xsoma, xsomaSkel, defaultSoma);
    if(layerSeq->layer <= 1) {
      if(layerSeq->xsoma != nullptr && !hasValid)
        return false;
      } else {
      if(!hasValid || layerSeq->xsoma->layerMask != Animation::XsomaClipData::LayerMask::UpperBody)
        return false;
      }
    }
  return true;
  }

float MdlVisual::animTime(const Animation::Sequence* sq) const {
  return sq != nullptr ? sq->totalTime(usesXsomaTimingFor(sq)) : 0.f;
  }

void MdlVisual::prepareXsomaPose(Npc* npc, bool pausePose) {
  if(groomRig)
    groomRig->hybridLegacyBaseTr.clear();
  const bool sidecars = useXsomaSidecars();
  if(!sidecars) {
    skInst->setUseXsomaSidecars(false);
    skInst->setXsomaShadowRig(nullptr, nullptr);
    return;
    }
  skInst->setXsomaShadowRig(bodyRig, xsomaSkeleton());

  const bool aimIkActive = skInst->aimIk().isActive() ||
                           skInst->aimWalk().isActive() ||
                           skInst->bowDrawIk().isActive() ||
                           skInst->quiverHandIk().weight() > 0.f;
  const bool ragdollActive = skInst->hasRagdollPose() || skInst->isRagdollBlending() ||
                             (npc != nullptr && npc->hasRagdoll());
  if(pausePose || aimIkActive || ragdollActive) {
    skInst->setUseXsomaSidecars(false);
    return;
    }

  const Skeleton* xsomaSkel = xsomaSkeleton();
  const bool      defaultSoma = isXsomaRig();
  bool hasBaseXsoma = false;
  bool hasIncompatibleBaseXsoma = false;
  bool hasUnmigratedOverlay = false;
  const size_t layerCount = skInst->logicalLayerCount();
  for(size_t i = 0; i < layerCount; ++i) {
    const auto* seq = resolveEffectiveSeq(skInst->logicalLayer(i));
    if(seq == nullptr)
      continue;
    const bool hasValidXsoma = seq->xsoma != nullptr &&
                               clipMatchesBoundSkeleton(*seq->xsoma, xsomaSkel, defaultSoma);
    if(seq->layer <= 1) {
      if(seq->xsoma != nullptr) {
        if(hasValidXsoma)
          hasBaseXsoma = true;
        else
          hasIncompatibleBaseXsoma = true;
        }
      } else {
      if(!hasValidXsoma || seq->xsoma->layerMask != Animation::XsomaClipData::LayerMask::UpperBody)
        hasUnmigratedOverlay = true;
      }
    }

  // Evaluates Pose on X-SOMA sidecars unless any layer > 1 lacks a valid UpperBody sidecar,
  // a base sidecar targets an incompatible skeleton, or an active wall-halt stand clip is unmigrated.
  const bool mmActive = (npc != nullptr && npc->isMotionMatchActive());
  const bool unmigratedHalt = hasUnmigratedHalt(*skInst, xsomaSkel, defaultSoma);
  (void)hasBaseXsoma;
  skInst->setUseXsomaSidecars(mmActive || (!hasUnmigratedOverlay && !hasIncompatibleBaseXsoma && !unmigratedHalt));
  }

bool MdlVisual::updateXsomaAnimation(Npc* npc, uint64_t dt, bool force, bool pausePose, uint64_t tickCount) {
  lastAnimPath     = AnimBackendPath::LegacyBip01;
  lastPathAParkour = false;
  lastAnimTick     = tickCount;

  if(groomRig) {
    groomRig->xsomaTickCount = tickCount;
    groomRig->hybridLegacyBaseTr.clear();
    }

  auto* xp = xsomaPose();
  if(xp == nullptr || !xp->isBound()) {
    if(groomRig) {
      groomRig->hybridOverlayActive = false;
      groomRig->hasCachedLeanInput  = false;
      groomRig->lastXsomaBaseSeq    = nullptr;
      groomRig->lastXsomaBaseOrigin = 0;
      }
    return false;
    }

  auto& gr = *groomRig;
  const bool wasActive     = xp->isActive();
  const bool sidecars      = useXsomaSidecars();
  const bool defaultSoma   = isXsomaRig();
  const auto activeLayers  = skInst->combatLayers(tickCount);

  std::array<XsomaPose::OverlayInput, XsomaPose::MaxOverlaySlots> ovInputs{};
  size_t ovCount = 0;
  bool allOverlaysXsomaUpperBody = true;
  const Pose::CombatLayer* baseLayer = nullptr;
  const Animation::Sequence* baseSeq = nullptr;

  for(const auto& l : activeLayers) {
    const auto* seq = resolveEffectiveSeq(l);
    if(seq == nullptr)
      continue;
    if(seq->layer <= 1) {
      baseLayer = &l;
      baseSeq   = seq;
      } else {
      const bool validOv = sidecars &&
                           seq->xsoma != nullptr &&
                           seq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::UpperBody &&
                           clipMatchesBoundSkeleton(*seq->xsoma, xp->skeleton(), defaultSoma);
      if(validOv) {
        if(ovCount < XsomaPose::MaxOverlaySlots) {
          const uint64_t localMs = (l.time >= l.start) ? (l.time - l.start) : 0;
          ovInputs[ovCount++] = {seq, seq->xsoma.get(), l.origin, localMs, 1.f};
          }
        } else {
        allOverlaysXsomaUpperBody = false;
        }
      }
    }

  // Path A: MotionMatcher (Layer 2A) or Parkour (Layer 2C)
  if(npc != nullptr && !pausePose && npc->updateMotionMatchVisual(dt, force)) {
    gr.hybridOverlayActive = false;
    gr.lastXsomaBaseSeq    = nullptr;
    gr.lastXsomaBaseOrigin = 0;
    lastAnimPath           = AnimBackendPath::MotionMatch;
    lastPathAParkour       = npc->isInParkourTraversal();

    if(!lastPathAParkour) {
      if(sidecars && (ovCount > 0 || xp->hasActiveOverlays()))
        xp->evaluateOverlays(ovInputs.data(), ovCount, tickCount);
      else if(!sidecars && xp->hasActiveOverlays())
        xp->clearOverlays(false, tickCount);
      } else if(xp->hasActiveOverlays()) {
      xp->clearOverlays(true, tickCount);
      }

    if(!wasActive && xp->isActive() && gr.hasCachedLeanInput)
      xp->updateLean(gr.cachedLeanInput);
    gr.hasCachedLeanInput = false;

    xp->flushSkeleton();
    skInst->applyShadowTransforms(xp->shadowTransform(), xp->shadowBoneCount());
    return true;
    }

  const bool aimIkActive = skInst->aimIk().isActive() ||
                           skInst->aimWalk().isActive() ||
                           skInst->bowDrawIk().isActive() ||
                           skInst->quiverHandIk().weight() > 0.f;
  const bool ragdollActive = skInst->hasRagdollPose() || skInst->isRagdollBlending() ||
                             (npc != nullptr && npc->hasRagdoll());
  const bool canEvaluateXsoma = sidecars && !pausePose && !aimIkActive && !ragdollActive;

  const bool baseHasXsoma = baseSeq != nullptr && baseSeq->xsoma != nullptr &&
                            clipMatchesBoundSkeleton(*baseSeq->xsoma, xp->skeleton(), defaultSoma);
  const bool unmigratedHalt = hasUnmigratedHalt(*skInst, xp->skeleton(), defaultSoma);

  // Path B Native: AnimationSolver base (with X-SOMA sidecar) + zero or more X-SOMA upper_body overlays
  if(canEvaluateXsoma && baseHasXsoma && allOverlaysXsomaUpperBody && !unmigratedHalt) {
    gr.hybridOverlayActive = false;
    lastAnimPath           = AnimBackendPath::XsomaNative;

    if(!xp->isActive()) {
      skInst->flushSkeleton();
      gr.rigPalette.resize(bodyRig->bones());
      const Matrix4x4* src = renderedPose.empty() ? skInst->transform() : renderedPose.data();
      const size_t srcCount = renderedPose.empty() ? skInst->boneCount() : renderedPose.size();
      RenderRig::Gait gait = gr.rigGait;
      const auto& rc = skInst->reachIk();
      const RenderRig::Hands rigHands{
        rigHold,
        {std::max(rigWorld, rc.weight(0)), std::max(rigWorld, rc.weight(1))},
        rc.openHandWeight(0),
        rc.openHandWeight(1)
        };
      if(src == nullptr || srcCount == 0 ||
         !bodyRig->solve(src, srcCount, gr.rigPalette.data(), rigHands, &gait, rigStep)) {
        const auto& bind = bodyRig->skeleton().tr;
        for(size_t i = 0; i < gr.rigPalette.size() && i < bind.size(); ++i)
          gr.rigPalette[i] = pos * bind[i];
        }
      if(xp->isReturning())
        xp->blendReturnPalette(pos, gr.rigPalette.data(), gr.rigPalette.size(), tickCount);
      gr.rigPaletteValid = true;
      xp->beginFromWorldPalette(pos, gr.rigPalette.data(), gr.rigPalette.size(), tickCount);
      }

    const bool switched = !wasActive ||
                          gr.lastXsomaBaseSeq != baseSeq ||
                          gr.lastXsomaBaseOrigin != baseLayer->origin;
    const uint64_t baseLocalMs = (baseLayer->time >= baseLayer->start) ? (baseLayer->time - baseLayer->start) : 0;

    const Animation::Sequence* haltSeq = skInst->haltSequence();
    const float haltWeight = skInst->haltWeight();
    const BodyState baseBs = BodyState(baseLayer->state & (BS_MAX | BS_FLAG_MASK));
    const bool cancelVerticalRoot = (baseBs == BS_CLIMB || baseBs == BS_SWIM ||
                                     baseBs == BS_DIVE  || baseBs == BS_JUMP);
    xp->evaluateXsomaClip(*baseSeq, *baseSeq->xsoma, baseLocalMs, switched, tickCount, pos,
                          baseLayer->origin, haltSeq, haltWeight, cancelVerticalRoot);

    gr.lastXsomaBaseSeq    = baseSeq;
    gr.lastXsomaBaseOrigin = baseLayer->origin;

    if(ovCount > 0 || xp->hasActiveOverlays())
      xp->evaluateOverlays(ovInputs.data(), ovCount, tickCount);

    if(!wasActive && xp->isActive() && gr.hasCachedLeanInput)
      xp->updateLean(gr.cachedLeanInput);
    gr.hasCachedLeanInput = false;

    xp->flushSkeleton();
    skInst->applyShadowTransforms(xp->shadowTransform(), xp->shadowBoneCount());
    return true;
    }

  // Hybrid Mode (Legacy BIP01 base + X-SOMA upper_body overlay) or Legacy BIP01 fallback
  gr.lastXsomaBaseSeq    = nullptr;
  gr.lastXsomaBaseOrigin = 0;
  gr.hasCachedLeanInput  = false;
  lastAnimPath           = AnimBackendPath::LegacyBip01;

  const bool enterHybridOverlay = canEvaluateXsoma && !baseHasXsoma && allOverlaysXsomaUpperBody &&
                                  (ovCount > 0 || xp->hasActiveOverlays());

  bool changed = false;
  if(xp->isActive()) {
    const bool immediate = (npc != nullptr && (npc->hasRagdoll() || npc->isDown())) ||
                           skInst->hasRagdollPose();
    const uint64_t incomingBlendInMs = baseSeq != nullptr ? baseSeq->blendIn : 180;
    const bool keepOverlays = !immediate && enterHybridOverlay;
    xp->beginReturnToLayer2B(tickCount, immediate, incomingBlendInMs, keepOverlays);
    changed = true;
    }

  if(enterHybridOverlay) {
    xp->evaluateOverlays(ovInputs.data(), ovCount, tickCount);
    gr.hybridOverlayActive = (ovCount > 0 || xp->hasActiveOverlays());
    changed = true;
    } else {
    gr.hybridOverlayActive = false;
    if(xp->hasActiveOverlays()) {
      xp->clearOverlays(aimIkActive || ragdollActive, tickCount);
      changed = true;
      }
    }

  if(xp->isReturning())
    changed = true;

  return changed;
  }

bool MdlVisual::syncXsomaShadowPose() {
  auto* xp = xsomaPose();
  if(xp == nullptr)
    return false;
  if(xp->isActive()) {
    xp->flushSkeleton();
    skInst->applyShadowTransforms(xp->shadowTransform(), xp->shadowBoneCount());
    return true;
    }
  if(isHybridOverlayActive()) {
    auto& gr = *groomRig;
    if(gr.hybridLegacyBaseTr.empty() && skInst->boneCount() > 0 && skInst->transform() != nullptr) {
      gr.hybridLegacyBaseTr.assign(skInst->transform(), skInst->transform() + skInst->boneCount());
      gr.hybridLegacyBasePos = pos;
      gr.rigPalette.resize(bodyRig->bones());
      RenderRig::Gait gait = gr.rigGait;
      const auto& rc = skInst->reachIk();
      const RenderRig::Hands rigHands{
        rigHold,
        {std::max(rigWorld, rc.weight(0)), std::max(rigWorld, rc.weight(1))},
        rc.openHandWeight(0),
        rc.openHandWeight(1)
        };
      if(bodyRig->solve(gr.hybridLegacyBaseTr.data(), gr.hybridLegacyBaseTr.size(),
                        gr.rigPalette.data(), rigHands, &gait, rigStep)) {
        xp->importWorldPalette(pos, gr.rigPalette.data(), gr.rigPalette.size(), gr.xsomaTickCount);
        }
      }
    xp->syncShadowBasePose();
    skInst->applyShadowTransforms(xp->shadowTransform(), xp->shadowBoneCount());
    return true;
    }
  return false;
  }

void MdlVisual::recordAnimCoverage(uint64_t dtMs, bool visibleOnScreen, std::string_view parkourKind) const {
  if(dtMs == 0 || !AnimCoverage::enabled())
    return;
  const double dtSec = double(dtMs) * 0.001;
  AnimCoverage::recordFramePath(lastAnimPath, dtSec, visibleOnScreen);

  const size_t layerCount = skInst != nullptr ? skInst->logicalLayerCount() : 0;
  if(lastAnimPath == AnimBackendPath::MotionMatch) {
    if(lastPathAParkour) {
      char keyBuf[96] = {};
      const std::string_view kind = parkourKind.empty() ? std::string_view("traversal") : parkourKind;
      const int n = std::snprintf(keyBuf, sizeof(keyBuf), "PARKOUR:%.*s", int(kind.size()), kind.data());
      if(n > 0)
        AnimCoverage::recordClip(AnimBackendPath::MotionMatch,
                                 std::string_view(keyBuf, std::min<size_t>(size_t(n), sizeof(keyBuf) - 1)),
                                 dtSec, visibleOnScreen);
      } else {
      AnimCoverage::recordClip(AnimBackendPath::MotionMatch, "LOCOMATCH:locomatch", dtSec, visibleOnScreen);
      }

    if(!lastPathAParkour && useXsomaSidecars()) {
      const Skeleton* xsomaSkel = xsomaSkeleton();
      const bool defaultSoma = isXsomaRig();
      for(size_t i = 0; i < layerCount; ++i) {
        const auto* seq = resolveEffectiveSeq(skInst->logicalLayer(i));
        if(seq != nullptr && seq->layer > 1 && seq->xsoma != nullptr &&
           seq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::UpperBody &&
           clipMatchesBoundSkeleton(*seq->xsoma, xsomaSkel, defaultSoma)) {
          AnimCoverage::recordClip(AnimBackendPath::XsomaNative, coverageClipKey(seq), dtSec, visibleOnScreen);
          }
        }
      }
    return;
    }

  if(lastAnimPath == AnimBackendPath::XsomaNative) {
    for(size_t i = 0; i < layerCount; ++i) {
      const auto* seq = resolveEffectiveSeq(skInst->logicalLayer(i));
      if(seq != nullptr)
        AnimCoverage::recordClip(AnimBackendPath::XsomaNative, coverageClipKey(seq), dtSec, visibleOnScreen);
      }
    return;
    }

  const bool hybrid = groomRig && groomRig->hybridOverlayActive;
  const Skeleton* xsomaSkel = xsomaSkeleton();
  const bool defaultSoma = isXsomaRig();
  for(size_t i = 0; i < layerCount; ++i) {
    const auto* seq = resolveEffectiveSeq(skInst->logicalLayer(i));
    if(seq == nullptr)
      continue;
    if(hybrid && seq->layer > 1 && seq->xsoma != nullptr &&
       seq->xsoma->layerMask == Animation::XsomaClipData::LayerMask::UpperBody &&
       clipMatchesBoundSkeleton(*seq->xsoma, xsomaSkel, defaultSoma)) {
      AnimCoverage::recordClip(AnimBackendPath::XsomaNative, coverageClipKey(seq), dtSec, visibleOnScreen);
      } else {
      AnimCoverage::recordClip(AnimBackendPath::LegacyBip01, coverageClipKey(seq), dtSec, visibleOnScreen);
      }
    }
  }
