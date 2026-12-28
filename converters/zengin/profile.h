#pragma once

#include <zenkit/Misc.hh>
#include <filesystem>

namespace ZenGin {
// Original installations identify the archive layout by executable, independently of locale.
zenkit::GameVersion detect(const std::filesystem::path& gothic);
}
