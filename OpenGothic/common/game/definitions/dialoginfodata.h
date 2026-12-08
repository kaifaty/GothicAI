#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace DialogInfoData {

struct Lesson {
  int32_t talent = 0;
  int32_t skill = 0;
  std::string title;
  };

// Stable C_INFO field order used by dialog-infos v3.
inline constexpr std::array<std::string_view,8> memberNames = {
  "C_INFO.NPC","C_INFO.NR","C_INFO.IMPORTANT","C_INFO.CONDITION","C_INFO.INFORMATION",
  "C_INFO.DESCRIPTION","C_INFO.TRADE","C_INFO.PERMANENT"
  };

struct Write {
  uint32_t member = 0;
  std::variant<int32_t,std::string,Lesson> value;
  };

using Rows = std::map<uint32_t,std::vector<Write>>;

struct AmbientBinding {
  uint32_t actor = 0;
  std::vector<uint32_t> topics;
  bool operator==(const AmbientBinding&) const = default;
  };

using AmbientBindings = std::map<std::string,AmbientBinding,std::less<>>;
std::optional<AmbientBindings> loadAmbient(const std::filesystem::path& base, std::string_view programSha);
void writeAmbient(const std::filesystem::path& base, std::string_view programSha, const AmbientBindings& bindings);

std::filesystem::path section(const std::filesystem::path& base, std::string_view programSha);
std::optional<Rows> load(const std::filesystem::path& base, std::string_view programSha);
void write(const std::filesystem::path& base, std::string_view programSha, const Rows& rows);

}
