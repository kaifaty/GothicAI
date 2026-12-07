#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class GameplayDefinitions;
namespace modkit { class ContentRegistry; }

class SvmDefinitions final {
  public:
    explicit SvmDefinitions(std::shared_ptr<const GameplayDefinitions> records);
    ~SvmDefinitions();

    void setContentRegistry(const modkit::ContentRegistry* registry, std::string_view locale = "default") noexcept;
    std::string_view find(std::string_view speech, int id);

  private:
    std::shared_ptr<const GameplayDefinitions> records;
    const modkit::ContentRegistry*             overrideRegistry = nullptr;
    std::string                                overrideLocale   = "default";
    bool                                       hasSvmOverrides  = false;
    std::vector<std::string>                   removedStringIds;
  };
