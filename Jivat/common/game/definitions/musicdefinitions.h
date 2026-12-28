#pragma once

#include "musicdefinitiondata.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class MusicDefinitions final {
  public:
    MusicDefinitions();

    struct Area {
      std::string world, tag;
      std::array<float,3> min, max;
      };
    const std::vector<Area>& areas() const { return musicAreas; }
    std::vector<uint32_t> phraseEnds(std::string_view file) const;

    const Def::MusicTheme* operator[](std::string_view name) const;
    std::pair<uint64_t, uint64_t> loopBounds(const Def::MusicTheme& theme) const;
    std::pair<uint64_t, uint64_t> loopBounds(std::string_view name) const;

  private:
    struct LoopBounds {
      uint64_t startMs = 0;
      uint64_t endMs   = 0;
      };

    void overlayFile(const std::filesystem::path& file);

    MusicDefinitionData::Themes   themes;
    std::vector<LoopBounds>       bounds;
    std::map<std::string, size_t> byName;
    std::vector<Area>             musicAreas;
    std::map<std::string, std::vector<uint32_t>, std::less<>> exits;
  };
