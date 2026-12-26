#include "scriptpaths.h"

#include <system_error>

namespace modkit {

bool isSafeModScriptPath(std::string_view relPath) {
  if(relPath.empty() || relPath.front() == '/' || relPath.find('\\') != std::string_view::npos)
    return false;
  if(relPath.find('\0') != std::string_view::npos || relPath.find(':') != std::string_view::npos)
    return false;
  if(relPath.size() <= 5 || relPath.substr(relPath.size() - 5) != ".luau")
    return false;
  size_t pos = 0;
  while(pos <= relPath.size()) {
    const size_t slash = relPath.find('/', pos);
    const std::string_view seg = (slash == std::string_view::npos)
      ? relPath.substr(pos)
      : relPath.substr(pos, slash - pos);
    if(seg.empty() || seg == "." || seg == "..")
      return false;
    if(slash == std::string_view::npos)
      break;
    pos = slash + 1;
    }
  return true;
  }

bool resolveModScriptPaths(const std::filesystem::path& modRoot,
                           const ModManifest& manifest,
                           std::vector<std::filesystem::path>& outScripts,
                           std::string& error) {
  outScripts.clear();
  std::error_code ec;
  const std::filesystem::path canonicalRoot = std::filesystem::weakly_canonical(modRoot, ec);
  if(ec || canonicalRoot.empty()) {
    error = "failed to canonicalize mod root '" + modRoot.string() + "'";
    return false;
    }

  auto isContained = [&](const std::filesystem::path& candidate) -> bool {
    std::error_code cec;
    const std::filesystem::path canon = std::filesystem::weakly_canonical(candidate, cec);
    if(cec || canon.empty())
      return false;
    auto itRoot = canonicalRoot.begin();
    auto itCand = canon.begin();
    for(; itRoot != canonicalRoot.end(); ++itRoot, ++itCand) {
      if(itCand == canon.end() || *itRoot != *itCand)
        return false;
      }
    return itCand != canon.end();
    };

  auto appendUnique = [&](const std::filesystem::path& path) {
    for(const auto& existing : outScripts) {
      if(existing == path)
        return;
      }
    outScripts.push_back(path);
    };

  if(!manifest.scripts.empty()) {
    for(const auto& rel : manifest.scripts) {
      if(!isSafeModScriptPath(rel)) {
        error = "mod '" + manifest.id + "' declares unsafe script path '" + rel + "'";
        return false;
        }
      const std::filesystem::path full = modRoot / std::filesystem::path(rel);
      if(!isContained(full)) {
        error = "mod '" + manifest.id + "' script path escapes mod root: '" + rel + "'";
        return false;
        }
      if(!std::filesystem::is_regular_file(full, ec) || ec) {
        error = "mod '" + manifest.id + "' declared script missing: '" + rel + "'";
        return false;
        }
      appendUnique(full);
      }
    return true;
    }

  static constexpr const char* kDefaultScripts[] = {
    "scripts/items.luau",
    "scripts/spells.luau",
    "scripts/main.luau",
    };
  for(const char* rel : kDefaultScripts) {
    const std::filesystem::path full = modRoot / rel;
    if(std::filesystem::is_regular_file(full, ec) && !ec) {
      if(!isContained(full)) {
        error = "mod '" + manifest.id + "' script path escapes mod root: '" + std::string(rel) + "'";
        return false;
        }
      appendUnique(full);
      }
    }
  return true;
  }

} // namespace modkit
