#pragma once

#include "world/records/spellrecord.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>

class GameplayDefinitions;

class SpellDefinitions final {
  public:
    explicit SpellDefinitions(const GameplayDefinitions& records);

    const SpellRecord& find(std::string_view instanceName) const;
    SpellRecord*       findMutable(std::string_view instanceName);

  private:
    std::map<std::string,std::shared_ptr<SpellRecord>,std::less<>> spl;
  };
