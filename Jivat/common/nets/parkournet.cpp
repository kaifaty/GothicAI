#include "parkournet.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace SmallNet {
namespace {

[[noreturn]] void failParkour(const std::string& reason) {
  throw std::runtime_error("parkour net: " + reason);
  }

inline float elu(float x) {
  return x >= 0.f ? x : std::expm1(x);
  }

inline float dot4(const float* a, const float* b, size_t n) {
  float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f;
  size_t i = 0;
  for(; i + 3 < n; i += 4) {
    s0 += a[i] * b[i];
    s1 += a[i + 1] * b[i + 1];
    s2 += a[i + 2] * b[i + 2];
    s3 += a[i + 3] * b[i + 3];
    }
  float sum = (s0 + s1) + (s2 + s3);
  for(; i < n; ++i)
    sum += a[i] * b[i];
  return sum;
  }

void linearInto(const float* input, const Linear& layer, float* output, bool applyElu) {
  const size_t inDim = layer.inputs;
  const size_t outDim = layer.outputs;
  const float* w = layer.weight.data();
  const float* b = layer.bias.data();
  for(size_t o = 0; o < outDim; ++o) {
    const float v = dot4(input, w + o * inDim, inDim) + b[o];
    output[o] = applyElu ? elu(v) : v;
    }
  }

// Exact Conv2d(kernel=3, stride=2, padding=1) + ELU on CHW float32 buffers.
void conv3x3Stride2Pad1Elu(const float* input, size_t inCh, size_t inH, size_t inW,
                           const float* weight, const float* bias, size_t outCh,
                           float* output) {
  const size_t outH = (inH + 2 - 3) / 2 + 1;
  const size_t outW = (inW + 2 - 3) / 2 + 1;
  const size_t inPlane = inH * inW;
  const size_t outPlane = outH * outW;

  for(size_t oc = 0; oc < outCh; ++oc) {
    const float bVal = bias[oc];
    const float* wOc = weight + oc * inCh * 9;
    float* outPlanePtr = output + oc * outPlane;
    for(size_t oy = 0; oy < outH; ++oy) {
      const int iy0 = int(oy) * 2 - 1;
      for(size_t ox = 0; ox < outW; ++ox) {
        const int ix0 = int(ox) * 2 - 1;
        float acc = bVal;
        for(size_t ic = 0; ic < inCh; ++ic) {
          const float* inPtr = input + ic * inPlane;
          const float* kPtr = wOc + ic * 9;
          for(int ky = 0; ky < 3; ++ky) {
            const int iy = iy0 + ky;
            if(iy < 0 || iy >= int(inH))
              continue;
            const float* row = inPtr + size_t(iy) * inW;
            const float* kRow = kPtr + size_t(ky) * 3;
            for(int kx = 0; kx < 3; ++kx) {
              const int ix = ix0 + kx;
              if(ix >= 0 && ix < int(inW))
                acc += row[size_t(ix)] * kRow[size_t(kx)];
              }
            }
          }
        outPlanePtr[oy * outW + ox] = elu(acc);
        }
      }
    }
  }

std::string requireString(const rapidjson::Value& obj, const char* name) {
  if(!obj.IsObject() || !obj.HasMember(name) || !obj[name].IsString())
    failParkour(std::string("missing string header field: ") + name);
  return {obj[name].GetString(), obj[name].GetStringLength()};
  }

} // namespace

Linear ParkourNet::loadLinear(const TensorFile& file, const std::string& prefix, size_t inDim, size_t outDim) {
  const auto& w = file.tensor(prefix + ".weight", {outDim, inDim});
  const auto& b = file.tensor(prefix + ".bias", {outDim});
  Linear layer;
  layer.inputs = inDim;
  layer.outputs = outDim;
  layer.weight = w.values;
  layer.bias = b.values;
  return layer;
  }

ParkourNet::Conv2d3x3 ParkourNet::loadConv(const TensorFile& file, const std::string& prefix,
                                           size_t inCh, size_t outCh) {
  const auto& w = file.tensor(prefix + ".weight", {outCh, inCh, 3, 3});
  const auto& b = file.tensor(prefix + ".bias", {outCh});
  Conv2d3x3 layer;
  layer.inCh = inCh;
  layer.outCh = outCh;
  layer.weight = w.values;
  layer.bias = b.values;
  return layer;
  }

ParkourNet::ParkourNet(const std::filesystem::path& path) {
  TensorFile file(path);
  const auto& hdr = file.header;
  if(requireString(hdr, "format") != "parkournet.v1")
    failParkour("unsupported format (expected parkournet.v1)");
  domainName = requireString(hdr, "domain");
  ckptSha = hdr.HasMember("checkpoint_sha256") && hdr["checkpoint_sha256"].IsString()
              ? std::string(hdr["checkpoint_sha256"].GetString(), hdr["checkpoint_sha256"].GetStringLength())
              : std::string();
  if(!hdr.HasMember("skill_bit") || !hdr["skill_bit"].IsUint64() || hdr["skill_bit"].GetUint64() >= 64)
    failParkour("invalid skill_bit (expected 0..63)");
  skillBitIndex = uint8_t(hdr["skill_bit"].GetUint64());

  if(hdr.HasMember("action_scale") && hdr["action_scale"].IsNumber()) {
    actScale = float(hdr["action_scale"].GetDouble());
    if(!std::isfinite(actScale) || actScale <= 0.f || actScale > 2.f)
      failParkour("invalid action_scale");
    }

  const auto& meanT = file.tensor("vec_norm.mean", {VecDim});
  const auto& varT  = file.tensor("vec_norm.var", {VecDim});
  for(size_t i = 0; i < VecDim; ++i) {
    vecMean[i] = meanT.values[i];
    const float v = std::max(varT.values[i], 0.01f);
    vecInvStd[i] = 1.0f / std::sqrt(v + 1.e-5f);
    }

  conv0  = loadConv(file, "hf_cnn.conv.0", 1, 16);
  conv1  = loadConv(file, "hf_cnn.conv.2", 16, 32);
  conv2  = loadConv(file, "hf_cnn.conv.4", 32, 32);
  hfFc   = loadLinear(file, "hf_cnn.fc", 32 * 3 * 3, HfOutDim);
  trunk0 = loadLinear(file, "trunk.0", TrunkIn, 512);
  trunk1 = loadLinear(file, "trunk.2", 512, 512);
  trunk2 = loadLinear(file, "trunk.4", 512, 256);
  mu     = loadLinear(file, "mu", 256, ActDim);
  }

void ParkourNet::evaluate(const float* vecObs, const float* heightmap21x21,
                          float* outAction28, Workspace& ws) const {
  for(size_t i = 0; i < VecDim; ++i) {
    const float raw = std::isfinite(vecObs[i]) ? vecObs[i] : 0.f;
    ws.trunkIn[i] = std::clamp((raw - vecMean[i]) * vecInvStd[i], -5.0f, 5.0f);
    }

  conv3x3Stride2Pad1Elu(heightmap21x21, 1, 21, 21, conv0.weight.data(), conv0.bias.data(), 16, ws.conv0.data());
  conv3x3Stride2Pad1Elu(ws.conv0.data(), 16, 11, 11, conv1.weight.data(), conv1.bias.data(), 32, ws.conv1.data());
  conv3x3Stride2Pad1Elu(ws.conv1.data(), 32, 6, 6, conv2.weight.data(), conv2.bias.data(), 32, ws.conv2.data());
  linearInto(ws.conv2.data(), hfFc, ws.trunkIn.data() + VecDim, false);

  linearInto(ws.trunkIn.data(), trunk0, ws.h0.data(), true);
  linearInto(ws.h0.data(), trunk1, ws.h1.data(), true);
  linearInto(ws.h1.data(), trunk2, ws.h2.data(), true);
  linearInto(ws.h2.data(), mu, outAction28, false);
  for(size_t i = 0; i < ActDim; ++i)
    outAction28[i] = std::tanh(outAction28[i]);
  }

ParkourClipBank::ParkourClipBank(const std::filesystem::path& path) {
  TensorFile file(path);
  const auto& hdr = file.header;
  if(requireString(hdr, "format") != "parkourclips.v1")
    failParkour("unsupported clip bank format (expected parkourclips.v1)");
  bankKind = requireString(hdr, "bank_kind");
  if(bankKind != "loco" && bankKind != "parkour")
    failParkour("unknown bank_kind: " + bankKind);
  if(hdr.HasMember("stand_pz") && hdr["stand_pz"].IsNumber())
    standPz = float(hdr["stand_pz"].GetDouble());
  if(!hdr.HasMember("num_frames") || !hdr["num_frames"].IsUint64() || hdr["num_frames"].GetUint64() == 0)
    failParkour("missing num_frames in clip bank");
  numFrames = size_t(hdr["num_frames"].GetUint64());
  if(!hdr.HasMember("num_clips") || !hdr["num_clips"].IsUint64() || hdr["num_clips"].GetUint64() == 0)
    failParkour("missing num_clips in clip bank");
  const size_t numClips = size_t(hdr["num_clips"].GetUint64());

  fRp = file.tensor("f_rp", {numFrames, 3}).values;
  fRr = file.tensor("f_rr", {numFrames, 4}).values;
  fLv = file.tensor("f_lv", {numFrames, 3}).values;
  fDp = file.tensor("f_dp", {numFrames, DofCount}).values;
  fKl = file.tensor("f_kl", {numFrames, KeyDim}).values;

  if(bankKind == "loco") {
    const auto& cm = file.tensor("c_meta", {numClips, 4}).values;
    locoClips.resize(numClips);
    for(size_t i = 0; i < numClips; ++i) {
      const uint32_t st = uint32_t(cm[i * 4 + 0]);
      const uint32_t ln = uint32_t(cm[i * 4 + 1]);
      if(ln == 0 || size_t(st) + size_t(ln) > numFrames)
        failParkour("loco clip out of bounds");
      locoClips[i] = {st, ln, uint8_t(cm[i * 4 + 2])};
      }
    if(!hdr.HasMember("num_queries") || !hdr["num_queries"].IsUint64() || hdr["num_queries"].GetUint64() == 0)
      failParkour("missing num_queries in loco clip bank");
    const size_t numQueries = size_t(hdr["num_queries"].GetUint64());
    const auto& fs = file.tensor("feat_scale", {FeatDim}).values;
    std::copy_n(fs.begin(), FeatDim, featScale.begin());
    qFeatsScaled = file.tensor("q_feats_scaled", {numQueries, FeatDim}).values;
    qFeatsSq     = file.tensor("q_feats_sq", {numQueries}).values;
    const auto& qm = file.tensor("q_meta", {numQueries, 10}).values;
    queries.resize(numQueries);
    for(size_t i = 0; i < numQueries; ++i) {
      const float* r = qm.data() + i * 10;
      QueryEntry e;
      e.clipId     = uint32_t(r[0]);
      e.frame      = uint32_t(r[1]);
      e.kind       = uint8_t(r[2]);
      e.speed      = r[3];
      e.stopDist   = r[4];
      e.dy12       = r[5];
      e.dy24       = r[6];
      e.clipEndSpd = r[7];
      e.vx0        = r[8];
      e.lat12      = r[9];
      if(e.clipId >= numClips)
        failParkour("query clip id out of bounds");
      queries[i] = e;
      }
    } else {
    const auto& cm = file.tensor("c_meta", {numClips, 6}).values;
    const bool hasNames = hdr.HasMember("clip_names") && hdr["clip_names"].IsArray() &&
                          hdr["clip_names"].Size() == numClips;
    parkourClips.resize(numClips);
    for(size_t i = 0; i < numClips; ++i) {
      const float* r = cm.data() + i * 6;
      const uint32_t st = uint32_t(r[0]);
      const uint32_t ln = uint32_t(r[1]);
      if(ln == 0 || size_t(st) + size_t(ln) > numFrames)
        failParkour("parkour clip out of bounds");
      ParkourClipMeta m;
      m.start        = st;
      m.length       = ln;
      m.skillBit     = uint8_t(r[2]);
      m.scenario     = uint8_t(r[3]);
      m.obstacleH    = r[4];
      m.maneuverKind = uint8_t(r[5]);
      if(hasNames && hdr["clip_names"][rapidjson::SizeType(i)].IsString()) {
        const auto& s = hdr["clip_names"][rapidjson::SizeType(i)];
        m.name.assign(s.GetString(), s.GetStringLength());
        }
      parkourClips[i] = std::move(m);
      }
    }
  }

ParkourClipBank::Frame ParkourClipBank::sampleFrame(size_t clipId, int32_t frameIdx) const {
  uint32_t start = 0;
  uint32_t len = 1;
  if(isLoco()) {
    const auto& c = locoClips.at(clipId);
    start = c.start;
    len = c.length;
    } else {
    const auto& c = parkourClips.at(clipId);
    start = c.start;
    len = c.length;
    }
  const uint32_t clamped = uint32_t(std::clamp(frameIdx, int32_t(0), int32_t(len - 1)));
  const size_t gi = size_t(start) + size_t(clamped);

  Frame out;
  std::memcpy(out.rootPos.data(),     fRp.data() + gi * 3,        3 * sizeof(float));
  std::memcpy(out.rootRotWxyz.data(), fRr.data() + gi * 4,        4 * sizeof(float));
  std::memcpy(out.linVel.data(),      fLv.data() + gi * 3,        3 * sizeof(float));
  std::memcpy(out.dofPos.data(),      fDp.data() + gi * DofCount, DofCount * sizeof(float));
  std::memcpy(out.keyLocal.data(),    fKl.data() + gi * KeyDim,   KeyDim * sizeof(float));
  return out;
  }

ParkourClipBank::LocoMatch ParkourClipBank::queryLoco(const std::array<float, FeatDim>& rawFeat,
                                                      const LocoQueryFilter& filter) const {
  LocoMatch best;
  if(!isLoco() || queries.empty())
    return best;

  std::array<float, FeatDim> qs{};
  float qSq = 0.f;
  for(size_t i = 0; i < FeatDim; ++i) {
    qs[i] = rawFeat[i] * featScale[i];
    qSq += qs[i] * qs[i];
    }

  // Match Phase 1 motion_matcher.py straight-line trajectory filter for forward locomotion
  // (not step_back = kind 7): prefer |dy24| <= 0.28 rad (~16 deg) & |lat12| <= 0.16 m,
  // falling back to |dy12| <= 0.35 rad, then unfiltered if no candidates match.
  const bool wantStraight = ((filter.allowedKindMask & (1u << 7)) == 0u);
  auto runPass = [&](int straightMode) -> LocoMatch {
    LocoMatch res;
    float bestCost = std::numeric_limits<float>::infinity();
    for(size_t i = 0; i < queries.size(); ++i) {
      const auto& e = queries[i];
      if(((filter.allowedKindMask >> e.kind) & 1u) == 0u)
        continue;
      if(straightMode == 2 && (e.dy24 > 0.28f || e.lat12 > 0.16f))
        continue;
      if(straightMode == 1 && e.dy12 > 0.35f)
        continue;
      if(e.speed > filter.maxV0 || e.speed < filter.minV0)
        continue;
      if(e.vx0 > filter.maxVx0 || e.clipEndSpd > filter.maxEndSpd)
        continue;

      const float* row = qFeatsScaled.data() + i * FeatDim;
      float d2 = qSq + qFeatsSq[i] - 2.f * dot4(qs.data(), row, FeatDim);
      if(d2 < 0.f)
        d2 = 0.f;

      if(filter.curClip >= 0 && int32_t(e.clipId) == filter.curClip &&
         std::abs(int32_t(e.frame) - filter.curFrame) <= 4) {
        d2 = std::max(0.f, d2 - filter.hysteresis);
        }

      if(d2 < bestCost) {
        bestCost   = d2;
        res.clipId = e.clipId;
        res.frame  = e.frame;
        res.cost   = d2;
        res.valid  = true;
        }
      }
    return res;
    };

  if(wantStraight) {
    best = runPass(2);
    if(!best.valid)
      best = runPass(1);
    }
  if(!best.valid)
    best = runPass(0);
  return best;
  }

int32_t ParkourClipBank::selectParkourClip(uint64_t enabledSkills, uint8_t maneuverKind, float obstacleHeightM) const {
  if(!isParkour())
    return -1;
  int32_t bestIdx = -1;
  float bestErr = std::numeric_limits<float>::infinity();
  for(size_t i = 0; i < parkourClips.size(); ++i) {
    const auto& c = parkourClips[i];
    if(c.skillBit >= 64 || ((enabledSkills >> c.skillBit) & 1ull) == 0ull)
      continue;
    if(c.maneuverKind != maneuverKind)
      continue;
    const float err = std::abs(c.obstacleH - obstacleHeightM);
    if(err < bestErr) {
      bestErr = err;
      bestIdx = int32_t(i);
      }
    }
  return bestIdx;
  }

} // namespace SmallNet
