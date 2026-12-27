#include "particlecontent_vm.h"

#include "basestore.h"
#include "daedalus/vm.h"
#include "game/definitions/definitiontypes.h"
#include "programdata.h"

#include <memory>
#include <stdexcept>

namespace ParticleContentVm {
namespace fs = std::filesystem;

namespace {
bool hasBase(const daedalus::DaedalusScript& script, std::string_view name) {
  const auto* symbol = script.find_symbol_by_name(ParticleContent::canonicalName(name));
  const auto* cls = script.find_symbol_by_name("C_PARTICLEFX");
  if(symbol == nullptr || cls == nullptr || symbol->type() != daedalus::DaedalusDataType::INSTANCE)
    return false;
  auto* parent = symbol;
  while(parent != nullptr && parent != cls)
    parent = script.find_symbol_by_index(parent->parent());
  return parent == cls;
  }

std::shared_ptr<Def::ParticleEffect> materializeFromVm(daedalus::DaedalusVm& vm, std::string_view name) {
  if(!hasBase(vm, name))
    return nullptr;
  auto result = std::make_shared<VmDef::ParticleEffect>();
  result->vis_tex_is_quadpoly = 1;
  vm.init_instance(result, ParticleContent::canonicalName(name));
  return std::make_shared<Def::ParticleEffect>(result->copy());
  }
} // namespace

ParticleContent::Catalog openCatalog(const fs::path& baseRoot) {
  const auto programs = baseRoot / "programs";
  if(fs::exists(programs / "programs.json")) {
    const auto index = ProgramData::readIndex(programs);
    const auto* source = ProgramData::particleFxProgram(index);
    if(source == nullptr)
      throw std::runtime_error("ParticleFx.dat missing from program base index");
    if(source->recordSha256 == EffectDefinitionData::stockParticleProgram)
      if(auto stock = ParticleContent::openStockCatalog(baseRoot))
        return std::move(*stock);
    std::string sha256;
    auto program = ProgramData::readProgram(index.path(*source), &sha256);
    if(sha256 != source->recordSha256)
      throw std::runtime_error("particle program identity differs from base index");
    auto script = daedalus::DaedalusScript::from_program(std::move(program));
    VmDef::ParticleEffect::register_(script);
    auto vm = std::make_shared<daedalus::DaedalusVm>(
        std::move(script), daedalus::DaedalusVmExecutionFlag::ALLOW_NULL_INSTANCE_ACCESS);
    ParticleContent::Catalog::Provider provider;
    provider.contains = [vm](std::string_view name) { return hasBase(*vm, name); };
    provider.hasField = [vm](std::string_view name) {
      const auto* cls = vm->find_symbol_by_name("C_PARTICLEFX");
      const auto* symbol = vm->find_symbol_by_name("C_PARTICLEFX." + std::string(name));
      return symbol != nullptr && symbol->is_member() && cls != nullptr && symbol->parent() == cls->index();
      };
    provider.materialize = [vm](std::string_view name) { return materializeFromVm(*vm, name); };
    return ParticleContent::Catalog(std::move(provider));
    }
  if(auto stock = ParticleContent::openStockCatalog(baseRoot))
    return std::move(*stock);
  throw BaseStore::Error("native game requires a prepared particle catalog");
  }

ParticleContent::Result check(const fs::path& baseRoot, const fs::path& contentRoot) {
  return ParticleContent::load(openCatalog(baseRoot), contentRoot);
  }

GameHost::ParticleNameCheck nameChecker(std::vector<fs::path> extraContentRoots) {
  struct State {
    std::optional<ParticleContent::Catalog> catalog;
    ParticleContent::Result own;
    std::vector<fs::path> extra;
    };
  auto state = std::make_shared<State>();
  state->extra = std::move(extraContentRoots);
  return [state = std::move(state)](std::string_view name, const fs::path& baseRoot,
                                    const fs::path& contentRoot, std::vector<std::string>& errors) {
    if(!state->catalog) {
      state->catalog.emplace(openCatalog(baseRoot));
      std::vector<fs::path> roots;
      if(!contentRoot.empty())
        roots.push_back(contentRoot);
      for(const auto& extra : state->extra) {
        if(!extra.empty() && extra != contentRoot)
          roots.push_back(extra);
        }
      state->own = ParticleContent::load(*state->catalog, roots);
      }
    errors = state->own.errors;
    return state->own.effects.count(std::string(name)) != 0 || state->catalog->contains(name);
    };
  }

} // namespace ParticleContentVm
