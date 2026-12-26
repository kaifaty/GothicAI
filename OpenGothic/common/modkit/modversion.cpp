#include "modversion.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace modkit {

namespace {

struct Version final {
  std::array<uint32_t,3> part{};
  size_t                 given = 0;
  };

std::optional<Version> parseVersion(std::string_view text) noexcept {
  Version out;
  for(;;) {
    const size_t dot  = text.find('.');
    const auto   part = text.substr(0, dot);
    if(out.given == out.part.size() || part.empty())
      return std::nullopt;
    const char* end = part.data() + part.size();
    const auto  res = std::from_chars(part.data(), end, out.part[out.given]);
    if(res.ec != std::errc{} || res.ptr != end)
      return std::nullopt;
    ++out.given;
    if(dot == std::string_view::npos)
      return out;
    text.remove_prefix(dot + 1);
    }
  }

struct Range final {
  enum Kind : uint8_t { Any, Exact, Compatible, AtLeast } kind = Any;
  Version from;
  };

std::optional<Range> parseRange(std::string_view text) noexcept {
  if(text == "*")
    return Range{};
  Range out;
  out.kind = Range::Exact;
  if(text.starts_with('^')) {
    out.kind = Range::Compatible;
    text.remove_prefix(1);
    }
  else if(text.starts_with(">=")) {
    out.kind = Range::AtLeast;
    text.remove_prefix(2);
    }
  const auto from = parseVersion(text);
  if(!from)
    return std::nullopt;
  out.from = *from;
  return out;
  }

} // namespace

bool isVersionRange(std::string_view range) noexcept {
  return parseRange(range).has_value();
  }

bool versionSatisfies(std::string_view version, std::string_view range) noexcept {
  const auto r = parseRange(range);
  if(!r)
    return false;
  if(r->kind == Range::Any)
    return true;
  const auto v = parseVersion(version.substr(0, version.find_first_of("-+")));
  if(!v)
    return false;
  const auto& have = v->part;
  const auto& from = r->from.part;
  if(r->kind == Range::Exact)
    return have == from;
  if(have < from)
    return false;
  if(r->kind == Range::AtLeast)
    return true;
  // The leftmost part that is not zero must stay the same.
  size_t fixed = 0;
  while(fixed + 1 < r->from.given && from[fixed] == 0)
    ++fixed;
  for(size_t i = 0; i <= fixed; ++i)
    if(have[i] != from[i])
      return false;
  return true;
  }

} // namespace modkit
