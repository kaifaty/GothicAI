#pragma once

#include "nets/socnet.h"
#include "society/society.h"

#include <cstddef>
#include <filesystem>
#include <vector>

class Serialize;

class SocietyPolicy final {
  public:
    SocietyPolicy(const std::filesystem::path& path, const Society::World& world);
    void choose(const Society::DecisionBatch& batch, std::vector<Society::Choice>& out);
    void saveState(Serialize& save) const;
    void restoreState(Serialize& save);

  private:
    SmallNet::SocNet            net;
    SmallNet::SocNet::Workspace ws;
    size_t                      actorCount = 0;
    std::vector<float>          hidden;
  };
