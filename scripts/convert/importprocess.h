#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ImportProcess {
  std::filesystem::path sibling(std::string_view name);

  // The importer writes progress to inherited stderr and one report (up to 64 KiB) to stdout.
  std::string run(const std::filesystem::path& program, const std::vector<std::filesystem::path>& args);
  }
