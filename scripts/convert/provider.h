#pragma once

#include <filesystem>
#include <string_view>
#include <optional>

namespace Provider {
  // Native Gothic II selections continue through BaseStore.
  struct Selection { std::filesystem::path path; bool combined=false; };
  std::optional<Selection> package(const std::filesystem::path& input, std::string_view game,
                                   std::string_view command, bool pinned);
  void gothic2(std::string_view part, const std::filesystem::path& input, const std::filesystem::path& temporary,
               const std::filesystem::path& previousBase={});
  }
