#include "modcontent.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace modkit {

namespace {

bool readTextFile(const std::filesystem::path& path, std::string& out, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if(!in) {
    error = "Failed to open file: " + path.string();
    return false;
    }
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
  }

std::string trimAscii(std::string_view sv) {
  size_t b = 0;
  size_t e = sv.size();
  while(b < e && std::isspace(static_cast<unsigned char>(sv[b])))
    ++b;
  while(e > b && std::isspace(static_cast<unsigned char>(sv[e - 1])))
    --e;
  return std::string(sv.substr(b, e - b));
  }

} // namespace

std::set<std::string> parseDisabledModIds(std::string_view raw) {
  std::set<std::string> out;
  size_t pos = 0;
  while(pos < raw.size()) {
    size_t sep = raw.find_first_of(",;", pos);
    if(sep == std::string_view::npos)
      sep = raw.size();
    auto token = trimAscii(raw.substr(pos, sep - pos));
    if(!token.empty())
      out.insert(std::move(token));
    pos = (sep < raw.size()) ? (sep + 1) : raw.size();
    }
  return out;
  }

std::set<std::string> disabledModIdsFromEnv() {
  if(const char* raw = std::getenv("OPENGOTHIC_MODS_DISABLED"); raw != nullptr && *raw != '\0')
    return parseDisabledModIds(raw);
  return {};
  }

std::filesystem::path activeModsRoot(std::string_view cliModsDir) {
  if(!cliModsDir.empty())
    return std::filesystem::path(cliModsDir);
  if(const char* envMods = std::getenv("OPENGOTHIC_MODS"); envMods != nullptr && *envMods != '\0')
    return std::filesystem::path(envMods);
  return {};
  }

bool discoverMods(const std::filesystem::path& modsRoot,
                  const std::set<std::string>& disabledIds,
                  std::vector<ModManifest>& outOrdered,
                  std::map<std::string, std::filesystem::path>& outDirByMod,
                  std::string& error) {
  outOrdered.clear();
  outDirByMod.clear();
  if(modsRoot.empty())
    return true;
  std::error_code ec;
  if(!std::filesystem::exists(modsRoot, ec) || !std::filesystem::is_directory(modsRoot, ec))
    return true;

  std::vector<std::filesystem::path> entries;
  for(const auto& entry : std::filesystem::directory_iterator(modsRoot, ec)) {
    if(entry.is_directory())
      entries.push_back(entry.path());
    }
  if(ec) {
    error = "Failed to scan mods directory '" + modsRoot.string() + "': " + ec.message();
    return false;
    }
  std::sort(entries.begin(), entries.end());

  std::vector<ModManifest> discovered;
  for(const auto& dir : entries) {
    const auto manifestPath = dir / "mod.json";
    if(!std::filesystem::is_regular_file(manifestPath, ec))
      continue;
    std::string text;
    if(!readTextFile(manifestPath, text, error))
      return false;
    ModManifest m;
    if(!ContentRegistry::parseManifestJson(text, m, error))
      return false;
    if(disabledIds.count(m.id) != 0)
      continue;
    outDirByMod[m.id] = dir;
    discovered.push_back(std::move(m));
    }

  if(!ContentRegistry::resolveLoadOrder(discovered, outOrdered, error))
    return false;
  return true;
  }

std::vector<std::filesystem::path> resolveModContentDirs(const std::filesystem::path& modsRoot,
                                                         const std::set<std::string>& disabledIds,
                                                         std::string& error) {
  std::vector<ModManifest> ordered;
  std::map<std::string, std::filesystem::path> dirByMod;
  if(!discoverMods(modsRoot, disabledIds, ordered, dirByMod, error))
    return {};

  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for(const auto& m : ordered) {
    const auto contentRoot = dirByMod.at(m.id) / "content";
    if(std::filesystem::is_directory(contentRoot, ec))
      out.push_back(contentRoot);
    }
  return out;
  }

} // namespace modkit
