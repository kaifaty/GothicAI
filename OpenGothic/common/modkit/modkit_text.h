#pragma once

#include "utils/ascii.h"

#include <string>
#include <string_view>

namespace modkit::detail {

inline std::string toLowerAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for(size_t i = 0; i < s.size(); ++i)
    out[i] = GothicText::asciiLower(s[i]);
  return out;
  }

inline std::string toUpperAscii(std::string_view s) {
  std::string out(s.size(), '\0');
  for(size_t i = 0; i < s.size(); ++i)
    out[i] = GothicText::asciiUpper(s[i]);
  return out;
  }

inline bool eqIgnoreCase(std::string_view a, std::string_view b) noexcept {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(GothicText::asciiLower(a[i]) != GothicText::asciiLower(b[i]))
      return false;
    }
  return true;
  }

} // namespace modkit::detail
