#include "motionmatch.h"

#include "animmath.h"
#include "ikmath.h"
#include "nets/smallnet.h"
#include "skeleton.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace {

asset::Quat normalizeQuat(float w, float x, float y, float z) {
  const float len2 = w * w + x * x + y * y + z * z;
  if(len2 > 1.e-12f) {
    const float inv = 1.f / std::sqrt(len2);
    return asset::Quat(w * inv, x * inv, y * inv, z * inv);
    }
  return asset::Quat(1.f, 0.f, 0.f, 0.f);
  }

asset::AnimationSample sampleFromMatrix(const Tempest::Matrix4x4& m) {
  asset::AnimationSample out;
  out.position = asset::Vec3(m.at(3, 0), m.at(3, 1), m.at(3, 2));
  const auto q = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(m)));
  out.rotation = normalizeQuat(q.w, q.x, q.y, q.z);
  return out;
  }

bool readStringArray(const rapidjson::Value& hdr, const char* key, std::vector<std::string>& out) {
  if(!hdr.IsObject() || !hdr.HasMember(key) || !hdr[key].IsArray())
    return false;
  const auto& arr = hdr[key].GetArray();
  out.clear();
  out.reserve(arr.Size());
  for(const auto& item : arr) {
    if(!item.IsString() || item.GetStringLength() == 0)
      return false;
    out.emplace_back(item.GetString(), item.GetStringLength());
    }
  return !out.empty();
  }

} // namespace

void MotionMatchBank::clear() {
  loaded      = false;
  clipFps     = 60.f;
  totalFrames = 0;
  numBlocks   = 0;
  boneNames.clear();
  clips.clear();
  frameClip.clear();
  frameLocal.clear();
  rootDeltas.clear();
  hipsLocalPos.clear();
  jointQuats.clear();
  contacts.clear();
  features.clear();
  featMean.fill(0.f);
  featStd.fill(1.f);
  blockMin.clear();
  blockMax.clear();
  blockFlagsAny.clear();
  blockFlagsAll.clear();
  }

bool MotionMatchBank::load(const std::filesystem::path& path) {
  clear();
  try {
    SmallNet::TensorFile file(path);
    const auto& hdr = file.header;

    if(!hdr.HasMember("format") || !hdr["format"].IsString() ||
       std::string_view(hdr["format"].GetString(), hdr["format"].GetStringLength()) != "locomatch.v1")
      return false;
    if(!hdr.HasMember("meta_magic") || !hdr["meta_magic"].IsUint64() || hdr["meta_magic"].GetUint64() != Magic)
      return false;

    if(!readStringArray(hdr, "bone_names", boneNames) || boneNames.size() < MinJoints)
      return false;
    std::vector<std::string> clipNames;
    if(!readStringArray(hdr, "clip_names", clipNames))
      return false;

    if(!hdr.HasMember("num_frames") || !hdr["num_frames"].IsUint64() || hdr["num_frames"].GetUint64() == 0)
      return false;
    const size_t N = size_t(hdr["num_frames"].GetUint64());
    const size_t C = clipNames.size();
    const size_t J = boneNames.size();
    const size_t B = (N + BlockSize - 1) / BlockSize;

    const auto& fpsT = file.tensor("meta_fps", {1});
    if(!std::isfinite(fpsT.values[0]) || fpsT.values[0] <= 0.f || fpsT.values[0] > 480.f)
      return false;

    const auto& rangesT   = file.tensor("clip_ranges", {C, 2});
    const auto& flagsT    = file.tensor("clip_flags", {C});
    const auto& rdT       = file.tensor("root_delta", {N, 4});
    const auto& hipsT     = file.tensor("hips_local_pos", {N, 3});
    const auto& quatsT    = file.tensor("joint_quats", {N, J, 4});
    const auto& contactsT = file.tensor("foot_contacts", {N, 4});
    const auto& featT     = file.tensor("features", {N, FeatDim});
    const auto& meanT     = file.tensor("feat_mean", {FeatDim});
    const auto& stdT      = file.tensor("feat_std", {FeatDim});
    const auto& bminT     = file.tensor("block_min", {B, FeatDim});
    const auto& bmaxT     = file.tensor("block_max", {B, FeatDim});

    for(size_t d = 0; d < FeatDim; ++d) {
      if(!std::isfinite(meanT.values[d]) || !std::isfinite(stdT.values[d]) || stdT.values[d] <= 1.e-6f)
        return false;
      featMean[d] = meanT.values[d];
      featStd[d]  = stdT.values[d];
      }

    for(size_t i = 0; i < B * FeatDim; ++i) {
      if(bminT.values[i] > bmaxT.values[i] + 1.e-5f)
        return false;
      }

    clips.resize(C);
    frameClip.assign(N, -1);
    frameLocal.assign(N, 0);
    for(size_t c = 0; c < C; ++c) {
      const float sf = rangesT.values[c * 2 + 0];
      const float lf = rangesT.values[c * 2 + 1];
      const float ff = flagsT.values[c];
      if(sf < 0.f || lf < 1.f || ff < 0.f)
        return false;
      const uint32_t st = uint32_t(std::lround(sf));
      const uint32_t ln = uint32_t(std::lround(lf));
      if(size_t(st) + size_t(ln) > N)
        return false;
      clips[c].name       = std::move(clipNames[c]);
      clips[c].startFrame = st;
      clips[c].frameCount = ln;
      clips[c].flags      = uint32_t(std::lround(ff));
      for(uint32_t lfIdx = 0; lfIdx < ln; ++lfIdx) {
        const size_t gf = size_t(st) + size_t(lfIdx);
        if(frameClip[gf] != -1)
          return false; // overlapping clip range
        frameClip[gf]  = int32_t(c);
        frameLocal[gf] = lfIdx;
        }
      }
    for(size_t gf = 0; gf < N; ++gf) {
      if(frameClip[gf] < 0)
        return false;
      }

    // Validate quaternion norms (reject zero/unnormalized corrupt data).
    for(size_t i = 0; i < N * J; ++i) {
      const float* q = quatsT.values.data() + i * 4;
      const float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
      if(n2 < 0.5f || n2 > 1.5f)
        return false;
      }

    clipFps      = fpsT.values[0];
    totalFrames  = N;
    numBlocks    = B;
    rootDeltas   = rdT.values;
    hipsLocalPos = hipsT.values;
    jointQuats   = quatsT.values;
    features     = featT.values;
    blockMin     = bminT.values;
    blockMax     = bmaxT.values;

    contacts.resize(N * 4);
    for(size_t i = 0; i < N * 4; ++i)
      contacts[i] = contactsT.values[i] >= 0.5f ? uint8_t(1) : uint8_t(0);

    blockFlagsAny.assign(B, 0u);
    blockFlagsAll.assign(B, 0xFFFFFFFFu);
    for(size_t b = 0; b < B; ++b) {
      const size_t f0 = b * BlockSize;
      const size_t f1 = std::min(N, f0 + BlockSize);
      uint32_t anyF = 0u;
      uint32_t allF = 0xFFFFFFFFu;
      for(size_t f = f0; f < f1; ++f) {
        const uint32_t cf = clips[size_t(frameClip[f])].flags;
        anyF |= cf;
        allF &= cf;
        }
      blockFlagsAny[b] = anyF;
      blockFlagsAll[b] = allF;
      }

    loaded = true;
    return true;
    } catch(const std::exception&) {
    clear();
    return false;
    }
  }

int32_t MotionMatchBank::findClipByName(std::string_view name) const {
  for(size_t i = 0; i < clips.size(); ++i) {
    if(clips[i].name == name)
      return int32_t(i);
    }
  return -1;
  }

std::vector<int32_t> MotionMatchBank::findClipsWithFlag(uint32_t flagMask) const {
  std::vector<int32_t> out;
  for(size_t i = 0; i < clips.size(); ++i) {
    if((clips[i].flags & flagMask) != 0u)
      out.push_back(int32_t(i));
    }
  return out;
  }

bool MotionMatchBank::bindSkeleton(const Skeleton& skel, SkeletonMap& outMap) const {
  outMap = SkeletonMap{};
  if(!loaded || skel.nodes.empty())
    return false;

  const size_t numBones = skel.nodes.size();
  outMap.numSkelBones   = numBones;
  outMap.hipsBone       = skel.findNode("Hips");
  outMap.leftFootBone   = skel.findNode("LeftFoot");
  outMap.rightFootBone  = skel.findNode("RightFoot");
  if(outMap.hipsBone >= numBones)
    return false;

  outMap.jointToSkelBone.assign(boneNames.size(), -1);
  size_t matched = 0;
  for(size_t j = 0; j < boneNames.size(); ++j) {
    const size_t nodeIdx = skel.findNode(boneNames[j]);
    if(nodeIdx < numBones) {
      outMap.jointToSkelBone[j] = int32_t(nodeIdx);
      ++matched;
      }
    }
  if(matched < MinJoints)
    return false;

  outMap.bindSamples.resize(numBones);
  for(size_t b = 0; b < numBones; ++b)
    outMap.bindSamples[b] = sampleFromMatrix(skel.nodes[b].tr);

  outMap.valid = true;
  return true;
  }

void MotionMatchBank::sampleFramePair(const SkeletonMap& map, size_t clipIdx, uint32_t f0, uint32_t f1, float alpha,
                                      asset::AnimationSample* outSamples, size_t numBones) const {
  if(!loaded || !map.valid || outSamples == nullptr || clipIdx >= clips.size())
    return;

  const size_t copyCount = std::min(numBones, map.bindSamples.size());
  for(size_t b = 0; b < copyCount; ++b)
    outSamples[b] = map.bindSamples[b];

  const auto& c = clips[clipIdx];
  const uint32_t cf0 = std::min(f0, c.frameCount - 1);
  const uint32_t cf1 = std::min(f1, c.frameCount - 1);
  const size_t gf0 = size_t(c.startFrame) + size_t(cf0);
  const size_t gf1 = size_t(c.startFrame) + size_t(cf1);
  const float a = std::clamp(alpha, 0.f, 1.f);

  const size_t J = boneNames.size();
  const float* qRow0 = jointQuats.data() + gf0 * J * 4;
  const float* qRow1 = jointQuats.data() + gf1 * J * 4;

  for(size_t j = 0; j < J; ++j) {
    const int32_t sb = map.jointToSkelBone[j];
    if(sb < 0 || size_t(sb) >= numBones)
      continue;
    const float* p0 = qRow0 + j * 4;
    const float* p1 = qRow1 + j * 4;
    const asset::Quat q0(p0[0], p0[1], p0[2], p0[3]);
    if(a <= 1.e-6f || gf0 == gf1) {
      outSamples[sb].rotation = q0;
      } else {
      const asset::Quat q1(p1[0], p1[1], p1[2], p1[3]);
      outSamples[sb].rotation = slerp(q0, q1, a);
      }
    }

  if(map.hipsBone < numBones) {
    const float* h0 = hipsLocalPos.data() + gf0 * 3;
    const float* h1 = hipsLocalPos.data() + gf1 * 3;
    outSamples[map.hipsBone].position = asset::Vec3(
      mixFloat(h0[0], h1[0], a),
      mixFloat(h0[1], h1[1], a),
      mixFloat(h0[2], h1[2], a));
    }
  }

bool MotionMatchBank::sampleClipAt(const SkeletonMap& map, int32_t clipIdx, float normalizedU,
                                   asset::AnimationSample* outSamples, size_t numBones) const {
  if(!loaded || !map.valid || outSamples == nullptr || clipIdx < 0 || size_t(clipIdx) >= clips.size())
    return false;
  const auto& c = clips[size_t(clipIdx)];
  if(c.frameCount == 0)
    return false;
  const float u = std::clamp(normalizedU, 0.f, 1.f);
  const float frameF = u * float(c.frameCount - 1);
  const uint32_t f0 = uint32_t(frameF);
  const uint32_t f1 = std::min(f0 + 1, c.frameCount - 1);
  const float alpha = frameF - float(f0);
  sampleFramePair(map, size_t(clipIdx), f0, f1, alpha, outSamples, numBones);
  return true;
  }

MotionMatchBank::RootDelta MotionMatchBank::rootDelta(size_t globalFrame) const {
  if(!loaded || globalFrame >= totalFrames)
    return {};
  const float* p = rootDeltas.data() + globalFrame * 4;
  return {p[0], p[1], p[2], p[3]};
  }

MotionMatchBank::FootContacts MotionMatchBank::footContacts(size_t globalFrame) const {
  if(!loaded || globalFrame >= totalFrames)
    return {};
  const uint8_t* c = contacts.data() + globalFrame * 4;
  return {c[0] != 0, c[1] != 0, c[2] != 0, c[3] != 0};
  }

void MotionMatchBank::rawFeatures(size_t globalFrame, float* out27) const {
  if(!loaded || globalFrame >= totalFrames || out27 == nullptr)
    return;
  const float* f = features.data() + globalFrame * FeatDim;
  for(size_t d = 0; d < FeatDim; ++d)
    out27[d] = f[d] * featStd[d] + featMean[d];
  }

bool MotionMatcher::bind(const MotionMatchBank* bank, const Skeleton& skel) {
  reset();
  bankPtr = nullptr;
  skelMap = MotionMatchBank::SkeletonMap{};
  if(bank == nullptr || !bank->isLoaded())
    return false;
  if(!bank->bindSkeleton(skel, skelMap))
    return false;
  bankPtr = bank;
  return true;
  }

void MotionMatcher::reset() {
  curClip         = -1;
  curFrame        = 0;
  curNextFrame    = 0;
  curAlpha        = 0.f;
  curFrameFloat   = 0.f;
  timeSinceSearch = 0.f;
  curContacts     = {};
  }

MotionMatcher::StepResult MotionMatcher::step(float dtSec, const MotionMatchQuery& query, bool forceSearch) {
  StepResult res;
  if(!isBound())
    return res;

  const auto tStart = std::chrono::steady_clock::now();
  const float dt = std::max(0.f, dtSec);
  const float fps = bankPtr->fps();
  const size_t N = bankPtr->frameCount();
  const size_t B = bankPtr->blockCount();

  bool nearClipEnd = false;
  if(curClip >= 0) {
    const auto& c = bankPtr->clip(size_t(curClip));
    const float adv = dt * fps;
    const float prevFrameF = curFrameFloat;
    float nextFrameF = prevFrameF + adv;

    if(c.frameCount <= 1) {
      nextFrameF = 0.f;
      nearClipEnd = (c.flags & MotionMatchBank::Loop) == 0u;
      } else if((c.flags & MotionMatchBank::Loop) != 0u) {
      const float lenF = float(c.frameCount);
      nextFrameF = std::fmod(nextFrameF, lenF);
      if(nextFrameF < 0.f)
        nextFrameF += lenF;
      } else {
      if(nextFrameF >= float(c.frameCount - 1)) {
        nextFrameF = float(c.frameCount - 1);
        nearClipEnd = true;
        }
      }

    // Integrate actor-local root delta across the step interval.
    if(adv > 0.f && c.frameCount > 0) {
      const uint32_t fA = std::min(uint32_t(prevFrameF), c.frameCount - 1);
      const size_t gfA = size_t(c.startFrame) + size_t(fA);
      const auto rd = bankPtr->rootDelta(gfA);
      res.rootDeltaCm = Tempest::Vec3(rd.dxCm * adv, rd.dyCm * adv, rd.dzCm * adv);
      res.rootYawDeltaRad = rd.dyawRad * adv;
      }

    curFrameFloat = nextFrameF;
    curFrame = std::min(uint32_t(curFrameFloat), c.frameCount - 1);
    curNextFrame = ((c.flags & MotionMatchBank::Loop) != 0u)
                     ? (curFrame + 1) % c.frameCount
                     : std::min(curFrame + 1, c.frameCount - 1);
    curAlpha = curFrameFloat - float(curFrame);
    timeSinceSearch += dt;
    }

  const bool needSearch = (curClip < 0) || forceSearch || query.hasHandoffOverride ||
                          nearClipEnd || (timeSinceSearch >= std::max(0.f, query.searchIntervalS));

  if(needSearch) {
    // 1. Assemble 27-D query vector in raw units, then Z-score normalize.
    std::array<float, MotionMatchBank::FeatDim> qRaw{};
    for(size_t i = 0; i < 3; ++i) {
      qRaw[i * 2 + 0]     = query.futurePosCm[i].x;
      qRaw[i * 2 + 1]     = query.futurePosCm[i].y;
      qRaw[6 + i * 2 + 0] = query.futureDir[i].x;
      qRaw[6 + i * 2 + 1] = query.futureDir[i].y;
      }

    if(query.hasHandoffOverride) {
      qRaw[12] = query.handoffPelvisVelCmS.x;
      qRaw[13] = query.handoffPelvisVelCmS.y;
      qRaw[14] = query.handoffYawRateRadS;
      qRaw[15] = query.handoffFootPosCm[0].x;
      qRaw[16] = query.handoffFootPosCm[0].y;
      qRaw[17] = query.handoffFootPosCm[0].z;
      qRaw[18] = query.handoffFootPosCm[1].x;
      qRaw[19] = query.handoffFootPosCm[1].y;
      qRaw[20] = query.handoffFootPosCm[1].z;
      qRaw[21] = query.handoffFootVelCmS[0].x;
      qRaw[22] = query.handoffFootVelCmS[0].y;
      qRaw[23] = query.handoffFootVelCmS[0].z;
      qRaw[24] = query.handoffFootVelCmS[1].x;
      qRaw[25] = query.handoffFootVelCmS[1].y;
      qRaw[26] = query.handoffFootVelCmS[1].z;
      } else {
      qRaw[12] = query.desiredVelCmS.x;
      qRaw[13] = query.desiredVelCmS.y;
      qRaw[14] = query.desiredYawRateRadS;
      if(curClip >= 0) {
        std::array<float, MotionMatchBank::FeatDim> curRaw{};
        const size_t curGf = size_t(bankPtr->clip(size_t(curClip)).startFrame) + size_t(curFrame);
        bankPtr->rawFeatures(curGf, curRaw.data());
        for(size_t d = 15; d < MotionMatchBank::FeatDim; ++d)
          qRaw[d] = curRaw[d];
        }
      }

    const float* mean = bankPtr->featureMean();
    const float* stdv = bankPtr->featureStd();
    std::array<float, MotionMatchBank::FeatDim> qNorm{};
    for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d)
      qNorm[d] = (qRaw[d] - mean[d]) / stdv[d];
    if(!query.hasHandoffOverride && curClip < 0) {
      for(size_t d = 15; d < MotionMatchBank::FeatDim; ++d)
        qNorm[d] = 0.f;
      }

    std::array<float, MotionMatchBank::FeatDim> w{};
    for(size_t d = 0; d < 6; ++d)   w[d] = query.trajPosWeight;
    for(size_t d = 6; d < 12; ++d)  w[d] = query.trajDirWeight;
    for(size_t d = 12; d < 15; ++d) w[d] = query.velWeight;
    for(size_t d = 15; d < 21; ++d) w[d] = query.footPosWeight;
    for(size_t d = 21; d < 27; ++d) w[d] = query.footVelWeight;

    const auto clipAllowed = [&](uint32_t flags) -> bool {
      if((flags & query.forbiddenFlags) != 0u)
        return false;
      if(query.requiredAnyFlags != 0u && (flags & query.requiredAnyFlags) == 0u)
        return false;
      return true;
      };

    const float* feats = bankPtr->normalizedFeatures();
    const float* bminAll = bankPtr->blockMinPtr();
    const float* bmaxAll = bankPtr->blockMaxPtr();

    float bestCost = std::numeric_limits<float>::infinity();
    int32_t bestClip = -1;
    uint32_t bestLocal = 0;

    // Seed with current cursor cost when valid so hysteresis prevents jitter and tightens AABB pruning.
    float curCursorCost = std::numeric_limits<float>::infinity();
    if(curClip >= 0 && !nearClipEnd) {
      const auto& cc = bankPtr->clip(size_t(curClip));
      if(clipAllowed(cc.flags)) {
        const size_t curGf = size_t(cc.startFrame) + size_t(curFrame);
        const float* row = feats + curGf * MotionMatchBank::FeatDim;
        float cost = 0.f;
        for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
          const float diff = qNorm[d] - row[d];
          cost += w[d] * diff * diff;
          }
        curCursorCost = std::max(0.f, cost - query.sameClipBonus);
        if(!forceSearch && !query.hasHandoffOverride) {
          bestCost  = curCursorCost;
          bestClip  = curClip;
          bestLocal = curFrame;
          }
        }
      }

    const float pruneMargin = std::max(0.f, query.sameClipBonus);

    // Coarse seed when bestCost is still +inf (e.g., forceSearch or first query) so AABB pruning
    // kicks in immediately from block 0 instead of scanning unpruned blocks until a good clip appears.
    if(!std::isfinite(bestCost)) {
      const size_t clipCount = bankPtr->clipCount();
      for(size_t ci = 0; ci < clipCount; ++ci) {
        const auto& c = bankPtr->clip(ci);
        if(!clipAllowed(c.flags) || c.frameCount == 0)
          continue;
        const uint32_t lf = (c.frameCount > 3 && (c.flags & MotionMatchBank::Loop) == 0u)
                                ? (c.frameCount / 2)
                                : 0u;
        const size_t gf = size_t(c.startFrame) + size_t(lf);
        const float* row = feats + gf * MotionMatchBank::FeatDim;
        float cost = 0.f;
        for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
          const float diff = qNorm[d] - row[d];
          cost += w[d] * diff * diff;
          }
        if(cost < bestCost) {
          bestCost  = cost;
          bestClip  = int32_t(ci);
          bestLocal = lf;
          }
        }
      }

    for(size_t b = 0; b < B; ++b) {
      const uint32_t anyF = bankPtr->blockFlagsOr(b);
      const uint32_t allF = bankPtr->blockFlagsAnd(b);
      if(query.requiredAnyFlags != 0u && (anyF & query.requiredAnyFlags) == 0u)
        continue;
      if((allF & query.forbiddenFlags) != 0u)
        continue;

      const float* bmin = bminAll + b * MotionMatchBank::FeatDim;
      const float* bmax = bmaxAll + b * MotionMatchBank::FeatDim;
      float lb = 0.f;
      const float pruneLimit = bestCost + pruneMargin;
      for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
        const float q = qNorm[d];
        float diff = 0.f;
        if(q < bmin[d])
          diff = bmin[d] - q;
        else if(q > bmax[d])
          diff = q - bmax[d];
        lb += w[d] * diff * diff;
        if(lb >= pruneLimit)
          break;
        }
      if(lb >= pruneLimit)
        continue;

      const size_t fStart = b * MotionMatchBank::BlockSize;
      const size_t fEnd = std::min(N, fStart + MotionMatchBank::BlockSize);
      for(size_t gf = fStart; gf < fEnd; ++gf) {
        const int32_t ci = bankPtr->frameClipIndex(gf);
        const auto& c = bankPtr->clip(size_t(ci));
        if(!clipAllowed(c.flags))
          continue;
        const uint32_t lf = bankPtr->frameLocalIndex(gf);
        if((c.flags & MotionMatchBank::Loop) == 0u && c.frameCount > 2 && lf + 2 >= c.frameCount)
          continue;

        const float* row = feats + gf * MotionMatchBank::FeatDim;
        float cost = 0.f;
        const float frameLimit = bestCost + pruneMargin;
        for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
          const float diff = qNorm[d] - row[d];
          cost += w[d] * diff * diff;
          if(cost >= frameLimit)
            break;
          }
        if(cost >= frameLimit)
          continue;
        if(curClip >= 0 && ci == curClip && std::abs(int32_t(lf) - int32_t(curFrame)) <= 4)
          cost = std::max(0.f, cost - query.sameClipBonus);

        if(cost + 1.e-4f < bestCost || bestClip < 0) {
          bestCost  = cost;
          bestClip  = ci;
          bestLocal = lf;
          }
        }
      }

    // Fallback: if all clips were excluded by end-frame guard, allow any allowed clip frame.
    if(bestClip < 0) {
      for(size_t gf = 0; gf < N; ++gf) {
        const int32_t ci = bankPtr->frameClipIndex(gf);
        if(!clipAllowed(bankPtr->clip(size_t(ci)).flags))
          continue;
        const float* row = feats + gf * MotionMatchBank::FeatDim;
        float cost = 0.f;
        for(size_t d = 0; d < MotionMatchBank::FeatDim; ++d) {
          const float diff = qNorm[d] - row[d];
          cost += w[d] * diff * diff;
          }
        if(cost < bestCost) {
          bestCost  = cost;
          bestClip  = ci;
          bestLocal = bankPtr->frameLocalIndex(gf);
          }
        }
      }

    if(bestClip >= 0) {
      const bool didSwitch = (bestClip != curClip) ||
                             (std::abs(int32_t(bestLocal) - int32_t(curFrame)) > 4);
      if(didSwitch || curClip < 0 || forceSearch || query.hasHandoffOverride) {
        const auto& bc = bankPtr->clip(size_t(bestClip));
        curClip       = bestClip;
        curFrame      = bestLocal;
        curNextFrame  = ((bc.flags & MotionMatchBank::Loop) != 0u)
                          ? (curFrame + 1) % bc.frameCount
                          : std::min(curFrame + 1, bc.frameCount - 1);
        curAlpha      = 0.f;
        curFrameFloat = float(curFrame);
        res.switched  = didSwitch;
        if(dt > 0.f) {
          const size_t gfBest = size_t(bc.startFrame) + size_t(curFrame);
          const auto rd = bankPtr->rootDelta(gfBest);
          const float adv = dt * fps;
          res.rootDeltaCm     = Tempest::Vec3(rd.dxCm * adv, rd.dyCm * adv, rd.dzCm * adv);
          res.rootYawDeltaRad = rd.dyawRad * adv;
          }
        }
      res.matchCost = bestCost;
      } else {
      res.matchCost = curCursorCost;
      }
    timeSinceSearch = 0.f;
    }

  const auto tEnd = std::chrono::steady_clock::now();
  lastQueryMicros = std::chrono::duration<double, std::micro>(tEnd - tStart).count();

  if(curClip >= 0) {
    const auto& c = bankPtr->clip(size_t(curClip));
    const size_t gf = size_t(c.startFrame) + size_t(curFrame);
    curContacts      = bankPtr->footContacts(gf);
    res.valid        = true;
    res.clipIndex    = curClip;
    res.frameIndex   = curFrame;
    res.fractionalFrame = curFrameFloat;
    res.footContacts = curContacts;
    res.lastQueryUs  = lastQueryMicros;
    }
  return res;
  }

void MotionMatcher::samplePose(asset::AnimationSample* outSamples, size_t numBones) const {
  if(!isBound() || curClip < 0 || outSamples == nullptr)
    return;
  bankPtr->sampleFramePair(skelMap, size_t(curClip), curFrame, curNextFrame, curAlpha, outSamples, numBones);
  }

bool MotionMatcher::sampleClipAt(int32_t clipIndex, float normalizedU, asset::AnimationSample* outSamples, size_t numBones) const {
  if(!isBound())
    return false;
  return bankPtr->sampleClipAt(skelMap, clipIndex, normalizedU, outSamples, numBones);
  }

int32_t MotionMatcher::findClipByName(std::string_view name) const {
  return bankPtr != nullptr ? bankPtr->findClipByName(name) : -1;
  }

std::vector<int32_t> MotionMatcher::findRecoverClips() const {
  return bankPtr != nullptr ? bankPtr->findRecoverClips() : std::vector<int32_t>{};
  }
