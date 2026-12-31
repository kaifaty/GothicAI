#include "socnet.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace SmallNet {
namespace {

[[noreturn]] void failSoc(const std::string& reason) {
  throw std::invalid_argument("socnet: "+reason);
  }

const rapidjson::Value& field(const rapidjson::Value& header, const char* name) {
  const auto it = header.FindMember(name);
  if(it==header.MemberEnd())
    failSoc(std::string("missing header field ")+name);
  return it->value;
  }

bool equal(const rapidjson::Value& value, std::string_view expected) {
  return value.IsString() && std::string_view(value.GetString(),value.GetStringLength())==expected;
  }

uint32_t readUint(const rapidjson::Value& header, const char* name) {
  const auto& value = field(header,name);
  if(!value.IsUint())
    failSoc(std::string("invalid unsigned header field ")+name);
  return value.GetUint();
  }

std::vector<std::string> readFeatureNames(const rapidjson::Value& header, const char* name) {
  const auto& value = field(header,name);
  if(!value.IsArray())
    failSoc(std::string("expected array for ")+name);
  std::vector<std::string> result;
  result.reserve(value.Size());
  std::unordered_set<std::string> seen;
  for(const auto& item:value.GetArray()) {
    if(!item.IsString() || item.GetStringLength()==0)
      failSoc(std::string("invalid feature name in ")+name);
    std::string text(item.GetString(),item.GetStringLength());
    if(!seen.insert(text).second)
      failSoc(std::string("duplicate feature name in ")+name+": "+text);
    result.push_back(std::move(text));
    }
  return result;
  }

Linear loadLinear(const TensorFile& file, const std::string& prefix, size_t inputs, size_t outputs) {
  return {
    inputs,
    outputs,
    file.tensor(prefix+".weight",{outputs,inputs}).values,
    file.tensor(prefix+".bias",{outputs}).values,
    };
  }

void hashFloats(uint64_t& hash, const std::vector<float>& values) noexcept {
  for(const float value:values) {
    const uint32_t bits = std::bit_cast<uint32_t>(value);
    for(unsigned shift=0; shift<32; shift+=8) {
      hash ^= (bits>>shift)&0xffu;
      hash *= 1099511628211ull;
      }
    }
  }

} // namespace

SocNet::SocNet(const std::filesystem::path& path) {
  const TensorFile file(path);
  const auto& header = file.header;
  if(!equal(field(header,"format"),"gothic-society-net"))
    failSoc("unsupported format");
  if(readUint(header,"version")!=FormatVersion)
    failSoc("unsupported socnet version");
  const auto& archVal = field(header,"architecture");
  if(!equal(archVal,"film-setpointer-mingru"))
    failSoc("unsupported architecture");
  arch.assign(archVal.GetString(),archVal.GetStringLength());

  featureVer = readUint(header,"feature_version");
  if(featureVer==0)
    failSoc("invalid feature_version");
  menu = size_t(readUint(header,"menu_size"));
  if(menu==0 || menu>MaxMenu)
    failSoc("invalid menu_size");

  fSelf = size_t(readUint(header,"self_dim"));
  fCtx = size_t(readUint(header,"ctx_dim"));
  fPersona = size_t(readUint(header,"persona_dim"));
  fOpt = size_t(readUint(header,"option_dim"));
  dModel = size_t(readUint(header,"model_dim"));
  dRnn = size_t(readUint(header,"rnn_dim"));

  if(fSelf==0 || fOpt==0)
    failSoc("invalid feature dimensions");
  if(dModel!=MaxModelDim)
    failSoc("unsupported model_dim (expected 64)");
  if(dRnn!=64 && dRnn!=MaxRnnDim)
    failSoc("unsupported rnn_dim (expected 64 or 128)");

  ownNames = readFeatureNames(header,"own_feature_names");
  optNames = readFeatureNames(header,"option_feature_names");
  if(ownNames.size()!=fSelf+fCtx+fPersona || optNames.size()!=fOpt)
    failSoc("feature names do not match declared dimensions");

  const auto& sha = field(header,"checkpoint_sha256");
  if(!sha.IsString() || sha.GetStringLength()!=64)
    failSoc("invalid checkpoint_sha256");
  ckptSha.assign(sha.GetString(),sha.GetStringLength());
  if(!std::all_of(ckptSha.begin(),ckptSha.end(),[](char c) { return (c>='0' && c<='9') || (c>='a' && c<='f'); }))
    failSoc("invalid checkpoint_sha256");

  const size_t expectedTensors = fPersona>0 ? 22u : 20u;
  if(file.tensors.size()!=expectedTensors)
    failSoc("unexpected tensor count");

  const size_t fSelfCtx = fSelf+fCtx;
  if(fPersona>0)
    filmLayer = loadLinear(file,"film",fPersona,2*dModel);
  selfIn = loadLinear(file,"self_in",fSelfCtx,dModel);
  selfHid = loadLinear(file,"self_hid",dModel,dModel);
  selfLnWeight = file.tensor("self_ln.weight",{dModel}).values;
  selfLnBias = file.tensor("self_ln.bias",{dModel}).values;
  mingruZ = loadLinear(file,"mingru_z",dModel,dRnn);
  mingruH = loadLinear(file,"mingru_h",dModel,dRnn);
  mingruProj = loadLinear(file,"mingru_proj",dRnn,dModel);
  optEnc = loadLinear(file,"opt_enc",fOpt,dModel);
  poolQ = loadLinear(file,"pool_q",dModel,dModel);
  setFuse = loadLinear(file,"set_fuse",2*dModel,dModel);
  optKey = loadLinear(file,"opt_key",dModel,dModel);

  invSqrtD = 1.0f/std::sqrt(float(dModel));

  if(fPersona>0) {
    hashFloats(wHash,filmLayer.weight);
    hashFloats(wHash,filmLayer.bias);
    }
  for(const auto* vec:{
        &selfIn.weight,&selfIn.bias,
        &selfHid.weight,&selfHid.bias,
        &selfLnWeight,&selfLnBias,
        &mingruZ.weight,&mingruZ.bias,
        &mingruH.weight,&mingruH.bias,
        &mingruProj.weight,&mingruProj.bias,
        &optEnc.weight,&optEnc.bias,
        &poolQ.weight,&poolQ.bias,
        &setFuse.weight,&setFuse.bias,
        &optKey.weight,&optKey.bias})
    hashFloats(wHash,*vec);
  }

uint16_t SocNet::evaluate(const float* ownRow, const float* optionsRow, const uint8_t* maskRow,
                          float* hiddenRow, Workspace& ws, float* outLogits) const {
  if(!ownRow || !optionsRow || !maskRow || !hiddenRow)
    throw std::invalid_argument("socnet: null input buffer");

  size_t kValid = 0;
  for(size_t j=0; j<menu; ++j) {
    if(maskRow[j]!=0)
      ws.validIdx[kValid++] = uint8_t(j);
    }
  if(kValid==0)
    throw std::invalid_argument("socnet: no allowed action");

  linear(ownRow,ws.h0.data(),selfIn,true);
  linear(ws.h0.data(),ws.h1.data(),selfHid,false);
  layerNorm(ws.h1.data(),ws.ln.data(),selfLnWeight.data(),selfLnBias.data(),dModel,1e-5f);

  if(fPersona>0) {
    linear(ownRow+fSelf+fCtx,ws.film.data(),filmLayer,false);
    for(size_t i=0; i<dModel; ++i)
      ws.hIn[i] = std::max(0.0f,ws.film[i]*ws.ln[i]+ws.film[dModel+i]);
    }
  else {
    for(size_t i=0; i<dModel; ++i)
      ws.hIn[i] = std::max(0.0f,ws.ln[i]);
    }

  minGruStep(ws.hIn.data(),hiddenRow,mingruZ,mingruH,ws.gruScratch.data());
  linear(hiddenRow,ws.hSelf.data(),mingruProj,false);

  size_t v = 0;
  for(; v+3<kValid; v+=4) {
    const float* inPtrs[4] = {
      optionsRow+size_t(ws.validIdx[v+0])*fOpt,
      optionsRow+size_t(ws.validIdx[v+1])*fOpt,
      optionsRow+size_t(ws.validIdx[v+2])*fOpt,
      optionsRow+size_t(ws.validIdx[v+3])*fOpt,
      };
    float* outPtrs[4] = {
      ws.optEmb.data()+(v+0)*dModel,
      ws.optEmb.data()+(v+1)*dModel,
      ws.optEmb.data()+(v+2)*dModel,
      ws.optEmb.data()+(v+3)*dModel,
      };
    linearBatch(inPtrs,outPtrs,4,optEnc,true);
    }
  for(; v<kValid; ++v) {
    const float* optIn = optionsRow+size_t(ws.validIdx[v])*fOpt;
    linear(optIn,ws.optEmb.data()+v*dModel,optEnc,true);
    }

  linear(ws.hSelf.data(),ws.poolQ.data(),poolQ,false);
  float maxAtt = -std::numeric_limits<float>::infinity();
  for(size_t i=0; i<kValid; ++i) {
    const float att = dot(ws.poolQ.data(),ws.optEmb.data()+i*dModel,dModel)*invSqrtD;
    if(!std::isfinite(att))
      throw std::runtime_error("socnet: nonfinite attention logit");
    ws.attLogits[i] = att;
    if(att>maxAtt)
      maxAtt = att;
    }

  float sumW = 0.0f;
  for(size_t i=0; i<kValid; ++i) {
    const float w = std::exp(ws.attLogits[i]-maxAtt);
    ws.attLogits[i] = w;
    sumW += w;
    }
  if(!(sumW>0.0f) || !std::isfinite(sumW))
    throw std::runtime_error("socnet: nonfinite attention weights");
  const float invSumW = 1.0f/sumW;

  std::fill_n(ws.cSet.data(),dModel,0.0f);
  for(size_t i=0; i<kValid; ++i) {
    const float alpha = ws.attLogits[i]*invSumW;
    const float* emb = ws.optEmb.data()+i*dModel;
    for(size_t d=0; d<dModel; ++d)
      ws.cSet[d] += alpha*emb[d];
    }

  std::copy_n(ws.hSelf.data(),dModel,ws.qFuseIn.data());
  std::copy_n(ws.cSet.data(),dModel,ws.qFuseIn.data()+dModel);
  linear(ws.qFuseIn.data(),ws.qFinal.data(),setFuse,true);

  if(outLogits!=nullptr)
    std::fill_n(outLogits,menu,-std::numeric_limits<float>::infinity());

  size_t bestIdx = menu;
  float bestLogit = -std::numeric_limits<float>::infinity();
  size_t kv = 0;
  for(; kv+3<kValid; kv+=4) {
    const float* inPtrs[4] = {
      ws.optEmb.data()+(kv+0)*dModel,
      ws.optEmb.data()+(kv+1)*dModel,
      ws.optEmb.data()+(kv+2)*dModel,
      ws.optEmb.data()+(kv+3)*dModel,
      };
    float* outPtrs[4] = {
      ws.optKeyBatch.data()+0*dModel,
      ws.optKeyBatch.data()+1*dModel,
      ws.optKeyBatch.data()+2*dModel,
      ws.optKeyBatch.data()+3*dModel,
      };
    linearBatch(inPtrs,outPtrs,4,optKey,false);
    for(size_t b=0; b<4; ++b) {
      const size_t j = ws.validIdx[kv+b];
      const float logit = dot(ws.qFinal.data(),outPtrs[b],dModel)*invSqrtD;
      if(!std::isfinite(logit))
        throw std::runtime_error("socnet: nonfinite action score");
      if(outLogits!=nullptr)
        outLogits[j] = logit;
      if(bestIdx==menu || logit>bestLogit) {
        bestIdx = j;
        bestLogit = logit;
        }
      }
    }
  for(; kv<kValid; ++kv) {
    const size_t j = ws.validIdx[kv];
    linear(ws.optEmb.data()+kv*dModel,ws.optKey.data(),optKey,false);
    const float logit = dot(ws.qFinal.data(),ws.optKey.data(),dModel)*invSqrtD;
    if(!std::isfinite(logit))
      throw std::runtime_error("socnet: nonfinite action score");
    if(outLogits!=nullptr)
      outLogits[j] = logit;
    if(bestIdx==menu || logit>bestLogit) {
      bestIdx = j;
      bestLogit = logit;
      }
    }

  return uint16_t(bestIdx);
  }

} // namespace SmallNet
