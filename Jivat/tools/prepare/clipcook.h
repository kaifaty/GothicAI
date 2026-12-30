#pragma once

#include <filesystem>
#include <string_view>

namespace ClipCook {
void prepare(const std::filesystem::path& base,std::string_view fingerprint,bool verifyPayload=true);
void selfTest(const std::filesystem::path& dir);
}
