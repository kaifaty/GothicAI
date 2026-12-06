#include "visualfxdefinitions.h"
#include "visualfxcontent.h"

#include <Tempest/Log>
#include <algorithm>
#include <cctype>

#include "basestore.h"
#include "contentcensus.h"
#include "effectdefinitiondata.h"
#include "graphics/visualfx.h"
#include "resources.h"
#include "utils/string_frm.h"

using namespace Tempest;

namespace {
std::string symbolName(std::string_view name) {
  std::string upper(name);
  std::transform(upper.begin(),upper.end(),upper.begin(),[](unsigned char c) {
    return char(std::toupper(c));
    });
  return upper;
  }

struct StackGuard final {
  std::vector<std::string>& stack;
  explicit StackGuard(std::vector<std::string>& stack, std::string name) : stack(stack) {
    stack.push_back(std::move(name));
    }
  ~StackGuard() {
    stack.pop_back();
    }
  };
}

VisualFxDefinitions::VisualFxDefinitions() {
  if(!Resources::isStandaloneMode()) {
    constexpr auto program = EffectDefinitionData::stockVisualProgram;
    const auto base = Resources::baseDir();
    const auto section = EffectDefinitionData::visualSection(base,program);
    try {
      auto records = EffectDefinitionData::readVisuals(base,program);
      effects.reserve(records.effects.size());
      keys.reserve(records.keys.size());
      for(auto& effect : records.effects)
        effects.emplace(std::move(effect.name),std::move(effect.value));
      for(auto& key : records.keys)
        keys.emplace(std::move(key.name),std::move(key.value));
      if(auto* census = Resources::contentCensus())
        census->replaced("VisualFx.dat","base/"+section.lexically_relative(base).generic_string());
      }
    catch(const std::runtime_error& error) {
      throw BaseStore::Error(section.string()+": "+error.what());
      }
    }

  auto loaded = VisualFxContent::load(Resources::contentDirs(),Resources::modDataDirs(),&effects,&keys,
                                      Resources::packageDirs(),Resources::contentDir());
  for(const auto& error : loaded.errors)
    Log::e("visualfx: skipped ",error);
  for(auto& [name,effect] : loaded.effects)
    effects.insert_or_assign(name,std::move(effect));
  for(auto& [name,key] : loaded.keys)
    keys.insert_or_assign(name,std::move(key));
  }

VisualFxDefinitions::~VisualFxDefinitions() = default;

const VisualFx* VisualFxDefinitions::get(std::string_view name) {
  if(name.empty())
    return nullptr;

  std::lock_guard<std::recursive_mutex> lock(sync);

  std::string cname = symbolName(name);
  auto it = vfx.find(cname);
  if(it!=vfx.end())
    return it->second.get();

  if(std::find(activeStack.begin(),activeStack.end(),cname)!=activeStack.end()) {
    Log::e("visualfx: recursive VFX cycle detected for \"",cname,"\"");
    return nullptr;
    }

  auto def = findEffect(cname);
  if(!def)
    return nullptr;

  StackGuard guard(activeStack,cname);

  std::array<std::optional<Def::ParticleEffectEmitKey>,int(SpellFxKey::Count)> keyDefs;
  std::vector<Def::ParticleEffectEmitKey> investDefs;
  static std::string_view keyName[int(SpellFxKey::Count)] = {
    "OPEN",
    "INIT",
    "CAST",
    "INVEST",
    "COLLIDE"
    };

  for(int i=0; i<int(SpellFxKey::Count); ++i) {
    string_frm kname(cname,"_KEY_",keyName[i]);
    keyDefs[size_t(i)] = findKey(kname);
    }

  for(int i=1; ; ++i) {
    string_frm kname(cname,"_KEY_INVEST_",i);
    auto key = findKey(kname);
    if(!key)
      break;
    investDefs.emplace_back(std::move(*key));
    }

  auto created = std::make_unique<VisualFx>(*def,keyDefs,investDefs);
  auto [inserted, _] = vfx.emplace(std::move(cname),std::move(created));
  inserted->second->dbgName = inserted->first.c_str();
  return inserted->second.get();
  }

std::optional<Def::EffectBase> VisualFxDefinitions::findEffect(std::string_view name) {
  if(name.empty())
    return std::nullopt;

  const auto it = effects.find(symbolName(name));
  if(it!=effects.end())
    return it->second;
  Log::e("invalid visual effect: \"",name,"\"");
  return std::nullopt;
  }

std::optional<Def::ParticleEffectEmitKey> VisualFxDefinitions::findKey(std::string_view name) {
  const auto it = keys.find(symbolName(name));
  if(it!=keys.end())
    return it->second;
  return std::nullopt;
  }
