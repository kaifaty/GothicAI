#pragma once

#include <string_view>

namespace modkit {

// Version requirements of `dependencies` in mod.json: "*", "1.2.3" (exactly this one), "^1.2" (from 1.2.0 up to the next
// breaking version) or ">=1.2". Missing parts are zero. In 0.x every minor version is a breaking one.
// The launcher repeats these rules in launcher/core/src/gothic_launcher/versions.py.
bool isVersionRange(std::string_view range) noexcept;

// A suffix of the version ("-beta", "+build") is not compared. A version that is not a number satisfies only "*".
bool versionSatisfies(std::string_view version, std::string_view range) noexcept;

} // namespace modkit
