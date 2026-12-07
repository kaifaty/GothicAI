#include "spelldefinitions.h"

#include "gameplaydefinitions.h"
#include "utils/string_frm.h"

#include <Tempest/Log>
#include <cctype>

using namespace Tempest;

SpellDefinitions::SpellDefinitions(const GameplayDefinitions& records) {
  for(auto& [name,spell] : records.spells())
    spl.emplace(std::move(name),std::make_shared<SpellRecord>(spell));
  }

const SpellRecord& SpellDefinitions::find(std::string_view instanceName) const {
  string_frm name("SPELL_",instanceName);
  for(auto& ch : name)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));

  if(const auto spell = spl.find(std::string_view(name)); spell!=spl.end())
    return *spell->second;
  Log::d("invalid spell [",instanceName.data(),"]");
  static constexpr SpellRecord szero = {};
  return szero;
  }

SpellRecord* SpellDefinitions::findMutable(std::string_view instanceName) {
  std::string upper;
  upper.reserve(6 + instanceName.size());
  for(char ch : instanceName)
    upper.push_back(char(std::toupper(static_cast<unsigned char>(ch))));
  if(!upper.starts_with("SPELL_"))
    upper.insert(0, "SPELL_");
  if(const auto spell = spl.find(std::string_view(upper)); spell!=spl.end())
    return spell->second.get();
  return nullptr;
  }
