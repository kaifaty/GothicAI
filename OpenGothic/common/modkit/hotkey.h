#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace modkit {

inline constexpr std::size_t MaxHotkeysPerMod = 6;

inline constexpr std::array<std::string_view, 24> AllowedModHotkeys = {
  "F6", "F7", "F8", "F9", "F10",
  "Alt+1", "Alt+2", "Alt+3", "Alt+4", "Alt+5", "Alt+6", "Alt+7", "Alt+8", "Alt+9",
  "Alt+G", "Alt+H", "Alt+J", "Alt+K", "Alt+L", "Alt+N", "Alt+P", "Alt+R", "Alt+U", "Alt+Y",
  };

inline bool isAllowedModHotkey(std::string_view key) noexcept {
  for(const auto k : AllowedModHotkeys)
    if(k == key)
      return true;
  return false;
  }

// Return the canonical key spelling, or an empty string for unsupported input.
std::string normalizeModHotkey(std::string_view raw);

// Accept a local name or a canonical ID in the calling package's namespace.
bool qualifyModKey(std::string_view modId, std::string_view rawId,
                   std::string& fullId, std::string& shortId);

} // namespace modkit
