#pragma once

namespace GothicText {

// Legacy resource and script identifiers fold ASCII while preserving every other byte.
constexpr char asciiLower(char c) {
  return c>='A' && c<='Z' ? char(c-'A'+'a') : c;
  }

constexpr char asciiUpper(char c) {
  return c>='a' && c<='z' ? char(c-'a'+'A') : c;
  }

}
