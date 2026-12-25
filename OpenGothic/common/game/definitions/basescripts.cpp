#include "basescripts.h"

#include "definitionjson.h"
#include "gamebasecontent.h"
#include "game/rpgvocabulary.h"
#include "modkit/modkit_text.h"
#include "modkit/rpg_story_programs.h"
#include "nativebasecatalog.h"
#include "outputunits.h"
#include "resources.h"
#include "resources_internal.h"
#include "contentcensus.h"
#include "utils/utf8.h"

#include <Tempest/Log>

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

using namespace Tempest;
using ResourcesInternal::censusSourcePath;
using ResourcesInternal::scriptDirectory;

namespace {
// Registered on construction so Resources loads Gothic's catalogs with the selected base.
class BaseScripts final : public GameBaseContent {
  public:
    void index(const std::filesystem::path& root) override {
      auto catalog = NativeBaseCatalog::read(root);
      auto units = OutputUnits::readIndex(root/"outputunits");
      if(!catalog.outputUnitSha256.empty()) {
        const auto* selected = units.selected(catalog.language);
        if(!selected || selected->sha256!=catalog.outputUnitSha256)
          throw std::runtime_error("selected output units differ from the native language profile");
        }
      nativeCatalog = std::move(catalog);
      baseOutputUnits = std::move(units);
      }

    void validate(const Files& validationArchives, const LooseCheck& validateLoose) const override {
      if(baseOutputUnits.archives!=validationArchives)
        throw std::runtime_error("selected base archives differ from output units base index: "+baseOutputUnits.dir.string());
      validateLoose(baseOutputUnits.looseFiles,"output units");
      Log::i("base: ",baseOutputUnits.records.size()," output units records from \"",baseOutputUnits.dir.string(),"\"");
      }

    int language() const override {
      return nativeCatalog ? nativeCatalog->language : -1;
      }

    GothicText::Codepage textEncoding() const override {
      return nativeCatalog ? nativeCatalog->profile->textEncoding : GothicText::Codepage::Windows1251;
      }

    OutputUnits::Index baseOutputUnits;
    std::optional<NativeBaseCatalog::Selection> nativeCatalog;
  };

BaseScripts scripts;
}

std::string_view baseFightCatalog() {
  return scripts.nativeCatalog ? std::string_view(scripts.nativeCatalog->fight) : std::string_view{};
  }

// Frozen compatibility mapping for pre-profile native catalogs. Only v8/v9
// lack the output-unit digest. Their original dialog IDs were unique lower-case symbols.
static modkit::StoryBindings legacyStoryBindings(const NativeBaseCatalog::Selection& catalog) {
  modkit::StoryBindings links;
  links.chapterGlobal = "KAPITEL";
  links.chapterTransition = "B_KAPITELWECHSEL";
  links.attributeCost = {"B_GETLEARNCOSTATTRIBUTE", "B_GETLEARNCOSTATTRIBUTE.OTH",
                         "B_GETLEARNCOSTATTRIBUTE.ATTRIBUT", {}, "B_GETLEARNCOSTATTRIBUTE.KOSTEN",
                         {{ATR_STRENGTH,{81,"str"}}, {ATR_DEXTERITY,{82,"dex"}}, {ATR_MANAMAX,{83,"mana_max"}}}};
  links.talentCost = {"B_GETLEARNCOSTTALENT", "B_GETLEARNCOSTTALENT.OTH", "B_GETLEARNCOSTTALENT.TALENT",
                      "B_GETLEARNCOSTTALENT.SKILL", "B_GETLEARNCOSTTALENT.KOSTEN",
                      {{TALENT_1H,{84,{}}}, {TALENT_2H,{85,{}}}, {TALENT_BOW,{86,{}}}, {TALENT_CROSSBOW,{87,{}}}}};
  for(const auto& row : catalog.identities.dialogs) {
    auto id = "base_gothic:" + modkit::detail::toLowerAscii(row.name);
    links.dialogSources.emplace(id, row.id);
    links.dialogIds.emplace(row.id, std::move(id));
    }
  return links;
  }

modkit::StoryBindings baseStoryBindings(const std::filesystem::path& baseDir,
                                        const NativeBaseCatalog::Selection& catalog) {
  if(catalog.outputUnitSha256.empty())
    return legacyStoryBindings(catalog);
  using namespace DefinitionJson;
  modkit::StoryBindings result;
  const auto doc = read(baseDir / "data" / "dialogs.json");
  const auto& meta = at(doc, "story_bindings");
  result.chapterGlobal = string(at(meta, "chapter_global"));
  result.chapterTransition = string(at(meta, "chapter_transition"));
  auto cost = [&](const char* key, bool skill) {
    modkit::CostBinding binding;
    const auto& op = at(meta, key);
    binding.function = string(at(op, "function"));
    binding.actor = string(at(op, "actor"));
    binding.argument = string(at(op, "argument"));
    binding.result = string(at(op, "result"));
    if(skill)
      binding.skill = string(at(op, "skill"));
    const auto& slots = at(op, "training");
    require(slots.IsArray(), "expected training slots");
    for(const auto& row : slots.GetArray()) {
      const auto index = integer(at(row, "aivar"));
      require(index >= 0 && uint32_t(index) < NpcInstance::aivar_count, "invalid training index");
      require(binding.training.try_emplace(integer(at(row, "id")), size_t(index), string(at(row, "attribute"))).second,
              "duplicate training slot");
      }
    return binding;
    };
  result.attributeCost = cost("attribute_cost", false);
  result.talentCost = cost("talent_cost", true);
  const auto& dialogs = at(doc, "dialogs");
  require(dialogs.IsArray(), "expected dialog records");
  for(const auto& row : dialogs.GetArray()) {
    const auto id = string(at(row, "id"));
    const auto& source = at(row, "source_id");
    require(source.IsUint() && result.dialogSources.emplace(id, source.GetUint()).second &&
            result.dialogIds.emplace(source.GetUint(), id).second, "invalid or duplicate dialog binding");
    }
  return result;
  }

const NativeBaseCatalog::Selection* baseNativeCatalog() {
  return scripts.nativeCatalog ? &*scripts.nativeCatalog : nullptr;
  }

const NativeBaseCatalog::Profile& baseStockProfile() {
  if(!scripts.nativeCatalog)
    throw std::runtime_error("missing native language profile");
  return *scripts.nativeCatalog->profile;
  }

const OutputUnits::Index& baseOutputUnitsIndex() {
  return scripts.baseOutputUnits;
  }

bool loadBaseOutputUnits(std::string_view request, int language,
                         std::vector<std::shared_ptr<asset::CutsceneBlock>>& blocks) {
  try {
    std::string_view branch;
    if(scripts.baseOutputUnits.findVfs(request,&branch)!=nullptr)
      return loadBaseOutputUnits(request,language,branch,blocks);
    const std::string name(request.substr(0,255));
    const OutputUnits::Source* source=scripts.baseOutputUnits.findHost("_work/Data/Scripts/content/CUTSCENE/"+name);
    branch="host_ordinary";
    if(source==nullptr && language>=0) {
      source=scripts.baseOutputUnits.findHost("_work/Data/"+std::string(scriptDirectory(language))+"/"+name);
      branch="host_localized";
      }
    if(source==nullptr) return false;
    return loadBaseOutputUnits(request,language,branch,blocks,std::filesystem::path(source->path).u16string());
    }
  catch(const BaseStore::Error&) { throw; }
  catch(const std::exception& error) { throw BaseStore::Error("output units "+std::string(request)+": "+error.what()); }
  }

bool loadBaseOutputUnits(std::string_view request, int language, std::string_view branch,
                         std::vector<std::shared_ptr<asset::CutsceneBlock>>& blocks,
                         std::u16string_view hostPath) {
  try {
    const auto& index = scripts.baseOutputUnits;
    const OutputUnits::Source* source = nullptr;
    if(hostPath.empty()) {
      std::string_view selectedBranch;
      source = index.findVfs(request,&selectedBranch);
      if(source==nullptr || selectedBranch!=branch)
        throw std::runtime_error("selected VFS source missing from output units base index");
      }
    else {
      source = index.findHost(censusSourcePath(std::filesystem::path(hostPath)));
      if(source==nullptr)
        throw std::runtime_error("selected host source missing from output units base index");
      if(!source->skipped.empty())
        return false;
      }
    if(!source->skipped.empty())
      throw std::runtime_error("selected VFS output units source skipped: "+source->skipped);
    const auto file = index.path(*source);
    std::string actualSha256;
    auto library = OutputUnits::readLibrary(file,&actualSha256);
    if(actualSha256!=source->recordSha256)
      throw std::runtime_error("output units record identity differs from base index");
    auto loaded = OutputUnits::sortedBlocks(library);
    blocks = std::move(loaded);
    if(auto* census = Resources::contentCensus()) {
      const auto record = "base/outputunits/"+file.filename().generic_string();
      census->replaced(request,record);
      census->outputUnits("GameScript::loadDialogOU",request,language,branch,record,actualSha256,
                          {source->origin,source->path,source->archive,source->sha256,source->size});
      }
    return true;
    }
  catch(const std::exception& error) {
    if(auto* census = Resources::contentCensus()) census->missing(request,error.what());
    throw BaseStore::Error("output units "+std::string(request)+": "+error.what());
    }
  }
