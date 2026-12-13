#pragma once

#include "game/fighttactic.h"

#include <cstddef>
#include <string_view>
#include <vector>

class FightAi final {
  public:
    using FA = FightTactic;

    explicit FightAi(std::string_view catalog = {});

    const FA& operator[](size_t i) const;

  private:
    std::vector<FA> fAi;
  };
