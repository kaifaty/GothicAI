#pragma once

#include "utils/ascii.h"

#include <string_view>

namespace modkit::detail {

inline bool asciiContainsLower(std::string_view haystack, std::string_view needle) {
  if(needle.empty() || haystack.size() < needle.size())
    return false;
  for(size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for(size_t j = 0; j < needle.size(); ++j) {
      if(GothicText::asciiLower(haystack[i + j]) != GothicText::asciiLower(needle[j])) {
        match = false;
        break;
        }
      }
    if(match)
      return true;
    }
  return false;
  }

} // namespace modkit::detail
