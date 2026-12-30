#include "societypolicy.h"

#include "game/serialize.h"

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

SocietyPolicy::SocietyPolicy(const std::filesystem::path& path, const Society::World& world)
  : net(path),
    actorCount(world.npcs.size()),
    hidden(actorCount*net.rnnDim(),0.0f) {
  const auto layout = Society::featureLayout(world);
  if(net.featureVersion()!=Society::FeatureVersion ||
     net.menuSize()!=world.config.decisions.menu ||
     net.menuSize()!=layout.stride ||
     net.selfDim()!=layout.selfDim ||
     net.ctxDim()!=layout.ctxDim ||
     net.personaDim()!=layout.personaDim ||
     net.ownFeatureNames()!=layout.own ||
     net.optionFeatureNames()!=layout.options)
    throw std::invalid_argument("society policy: incompatible weight file or feature layout");
  }

void SocietyPolicy::choose(const Society::DecisionBatch& batch, std::vector<Society::Choice>& out) {
  const size_t n = batch.size();
  const size_t menuSize = net.menuSize();
  const size_t ownDim = net.ownDim();
  const size_t optDim = net.optionDim();
  const size_t rnnDim = net.rnnDim();
  if(batch.stride!=menuSize || batch.mask.size()!=n*menuSize || batch.own.size()!=n*ownDim ||
     batch.options.size()!=n*menuSize*optDim)
    throw std::invalid_argument("society policy: invalid decision batch layout");
  out.clear();
  out.reserve(n);
  for(size_t row=0; row<n; ++row) {
    const uint32_t npc = batch.npc[row];
    if(size_t(npc)>=actorCount)
      throw std::out_of_range("society policy: actor index out of range");
    const uint16_t choice = net.evaluate(
      batch.own.data()+row*ownDim,
      batch.options.data()+row*menuSize*optDim,
      batch.mask.data()+row*menuSize,
      hidden.data()+size_t(npc)*rnnDim,
      ws);
    out.push_back({npc,choice,Society::Chooser::Net});
    }
  }

void SocietyPolicy::saveState(Serialize& save) const {
  save.write(net.weightsHash(),uint32_t(actorCount),uint32_t(net.rnnDim()));
  if(!hidden.empty())
    save.writeBytes(hidden.data(),hidden.size()*sizeof(float));
  }

void SocietyPolicy::restoreState(Serialize& save) {
  uint64_t hash = 0;
  uint32_t actors = 0;
  uint32_t rnn = 0;
  save.read(hash,actors,rnn);
  if(hash!=net.weightsHash() || size_t(actors)!=actorCount || size_t(rnn)!=net.rnnDim())
    throw std::invalid_argument("society policy: saved weights or actor count mismatch");
  std::vector<float> restored(hidden.size());
  if(!restored.empty()) {
    save.readBytes(restored.data(),restored.size()*sizeof(float));
    for(const float value:restored) {
      if(!std::isfinite(value) || std::abs(value)>1.0e6f)
        throw std::invalid_argument("society policy: invalid saved hidden state");
      }
    }
  hidden = std::move(restored);
  }
