#include "modcontent.h"

#include "worldadapter.h"
#include "utils/utf8path.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace modkit {

namespace {

bool readTextFile(const std::filesystem::path& path, std::string& out, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if(!in) {
    error = "Failed to open file: " + FileUtil::pathToUtf8(path);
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

const char* damageTypeName(uint32_t dt) noexcept {
  switch(dt) {
    case DamageType::BLUNT: return "Blunt";
    case DamageType::EDGE:  return "Edge";
    case DamageType::FIRE:  return "Fire";
    case DamageType::FLY:   return "Fly";
    case DamageType::MAGIC: return "Magic";
    case DamageType::POINT: return "Point";
    case DamageType::FALL:  return "Fall";
    default:                return nullptr;
    }
  }

const char* reqAttributeLabel(int32_t atr) noexcept {
  switch(uint32_t(atr)) {
    case NpcAttribute::STRENGTH:      return "Req. Strength";
    case NpcAttribute::DEXTERITY:     return "Req. Dexterity";
    case NpcAttribute::MANA:
    case NpcAttribute::MANA_MAX:      return "Req. Mana";
    case NpcAttribute::HITPOINTS:
    case NpcAttribute::HITPOINTS_MAX: return "Req. HP";
    default:                          return nullptr;
    }
  }

} // namespace

std::string SaveModDiff::shortWarning(size_t maxNames) const {
  if(!hasWarning())
    return {};
  const size_t cap = std::max<size_t>(1, maxNames);
  std::ostringstream oss;
  if(!missingMods.empty()) {
    oss << "Missing mods: ";
    const size_t shown = std::min(cap, missingMods.size());
    for(size_t i = 0; i < shown; ++i) {
      if(i > 0)
        oss << ", ";
      oss << missingMods[i].id;
      }
    if(missingMods.size() > shown)
      oss << " (+" << (missingMods.size() - shown) << ")";
    }
  if(!changedMods.empty()) {
    if(!missingMods.empty())
      oss << "; ";
    oss << "Changed mods: ";
    const size_t shown = std::min(cap, changedMods.size());
    for(size_t i = 0; i < shown; ++i) {
      if(i > 0)
        oss << ", ";
      const auto& c = changedMods[i];
      oss << c.id << " (" << c.savedVersion << "->" << c.activeVersion << ")";
      }
    if(changedMods.size() > shown)
      oss << " (+" << (changedMods.size() - shown) << ")";
    }
  return oss.str();
  }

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
    return FileUtil::pathFromUtf8(cliModsDir);
  return FileUtil::envPath("OPENGOTHIC_MODS");
  }

bool discoverMods(const std::filesystem::path& modsRoot,
                  const std::set<std::string>& disabledIds,
                  std::vector<ModManifest>& outOrdered,
                  std::map<std::string, std::filesystem::path>& outDirByMod,
                  std::string& error,
                  bool includeGames,
                  const std::filesystem::path& rootGameDir) {
  outOrdered.clear();
  outDirByMod.clear();
  std::error_code ec;
  std::vector<ModManifest> discovered;
  std::string rootGameId;

  if(!rootGameDir.empty()) {
    const auto rootManifestPath = rootGameDir / "mod.json";
    if(std::filesystem::is_regular_file(rootManifestPath, ec)) {
      std::string text;
      if(!readTextFile(rootManifestPath, text, error))
        return false;
      ModManifest rootManifest;
      if(!ContentRegistry::parseManifestJson(text, rootManifest, error))
        return false;
      if(disabledIds.count(rootManifest.id) != 0) {
        error = "Root game package '" + rootManifest.id + "' cannot be disabled";
        return false;
        }
      rootGameId = rootManifest.id;
      outDirByMod[rootManifest.id] = rootGameDir;
      discovered.push_back(std::move(rootManifest));
      }
    }

  if(!modsRoot.empty() && std::filesystem::exists(modsRoot, ec) && std::filesystem::is_directory(modsRoot, ec)) {
    std::vector<std::filesystem::path> entries;
    for(const auto& entry : std::filesystem::directory_iterator(modsRoot, ec)) {
      if(entry.is_directory())
        entries.push_back(entry.path());
      }
    if(ec) {
      error = "Failed to scan mods directory '" + FileUtil::pathToUtf8(modsRoot) + "': " + ec.message();
      return false;
      }
    std::sort(entries.begin(), entries.end());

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
      if(!rootGameId.empty() && m.id == rootGameId)
        continue;
      if(!includeGames && m.kind == ModKind::Game)
        continue;
      if(disabledIds.count(m.id) != 0)
        continue;
      outDirByMod[m.id] = dir;
      discovered.push_back(std::move(m));
      }
    }

  if(discovered.empty())
    return true;
  if(!ContentRegistry::resolveLoadOrder(discovered, outOrdered, error))
    return false;
  return true;
  }

bool resolveStandaloneGame(std::string_view gameSpec,
                           std::string_view cliModsDir,
                           ModManifest& outGameManifest,
                           std::filesystem::path& outGameDir,
                           std::string& error) {
  outGameManifest = ModManifest{};
  outGameDir.clear();
  if(gameSpec.empty()) {
    error = "empty --game specification";
    return false;
    }

  std::error_code ec;
  auto tryDir = [&](const std::filesystem::path& dir) -> bool {
    const auto manifestPath = dir / "mod.json";
    if(!std::filesystem::is_regular_file(manifestPath, ec))
      return false;
    std::string text;
    if(!readTextFile(manifestPath, text, error))
      return false;
    ModManifest m;
    if(!ContentRegistry::parseManifestJson(text, m, error))
      return false;
    if(m.kind != ModKind::Game || !m.game.has_value()) {
      error = "Package at '" + FileUtil::pathToUtf8(dir) + "' is not a standalone game (expected kind=\"game\")";
      return false;
      }
    outGameManifest = std::move(m);
    outGameDir = std::filesystem::weakly_canonical(dir, ec);
    if(ec || outGameDir.empty())
      outGameDir = dir;
    return true;
    };

  const auto directPath = FileUtil::pathFromUtf8(gameSpec);
  if(std::filesystem::is_directory(directPath, ec) &&
     std::filesystem::is_regular_file(directPath / "mod.json", ec)) {
    return tryDir(directPath);
    }

  // Search by mod ID inside active mods root and standard relative paths.
  std::vector<std::filesystem::path> roots;
  if(auto active = activeModsRoot(cliModsDir); !active.empty())
    roots.push_back(std::move(active));
  roots.emplace_back("mods");
  roots.emplace_back("mods/examples");
  for(const auto& root : roots) {
    if(!std::filesystem::is_directory(root, ec))
      continue;
    const auto direct = root / directPath;
    if(std::filesystem::is_directory(direct, ec) &&
       std::filesystem::is_regular_file(direct / "mod.json", ec)) {
      return tryDir(direct);
      }
    for(const auto& entry : std::filesystem::directory_iterator(root, ec)) {
      if(!entry.is_directory())
        continue;
      const auto manifestPath = entry.path() / "mod.json";
      if(!std::filesystem::is_regular_file(manifestPath, ec))
        continue;
      std::string text;
      std::string parseErr;
      ModManifest m;
      if(readTextFile(manifestPath, text, parseErr) &&
         ContentRegistry::parseManifestJson(text, m, parseErr) &&
         m.id == gameSpec && m.kind == ModKind::Game && m.game.has_value()) {
        outGameManifest = std::move(m);
        outGameDir = std::filesystem::weakly_canonical(entry.path(), ec);
        if(ec || outGameDir.empty())
          outGameDir = entry.path();
        return true;
        }
      }
    }

  error = "Standalone game package not found: '" + std::string(gameSpec) + "'";
  return false;
  }

std::filesystem::path findEngineCoreDir(std::string_view cliEngineCoreDir) {
  std::error_code ec;
  auto validCore = [&](const std::filesystem::path& p) {
    return !p.empty() &&
           std::filesystem::is_directory(p, ec) &&
           std::filesystem::is_regular_file(p / "fonts" / "engine_font.json", ec);
    };

  if(!cliEngineCoreDir.empty()) {
    const auto p = FileUtil::pathFromUtf8(cliEngineCoreDir);
    if(validCore(p))
      return std::filesystem::weakly_canonical(p, ec);
    }
  if(const auto p = FileUtil::envPath("OPENGOTHIC_ENGINE_CORE"); validCore(p))
    return std::filesystem::weakly_canonical(p, ec);

  std::filesystem::path cur = std::filesystem::current_path(ec);
  for(int depth = 0; depth < 6 && !cur.empty(); ++depth) {
    const auto candidate = cur / "assets" / "engine-core";
    if(validCore(candidate))
      return candidate;
    const auto parent = cur.parent_path();
    if(parent == cur)
      break;
    cur = parent;
    }
  return {};
  }

bool parseSavedGameId(std::string_view savedManifestJson, std::string& outGameId) {
  outGameId.clear();
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(savedManifestJson.data(), savedManifestJson.size());
  if(doc.HasParseError() || !doc.IsObject())
    return false;
  auto it = doc.FindMember("game_id");
  if(it == doc.MemberEnd() || !it->value.IsString())
    return false;
  outGameId.assign(it->value.GetString(), it->value.GetStringLength());
  return !outGameId.empty();
  }

std::vector<ModManifest> activeModManifests(std::string_view cliModsDir, std::string* errorOut) {
  const auto root = activeModsRoot(cliModsDir);
  if(root.empty())
    return {};
  const auto disabled = disabledModIdsFromEnv();
  std::vector<ModManifest> ordered;
  std::map<std::string, std::filesystem::path> dirByMod;
  std::string err;
  if(!discoverMods(root, disabled, ordered, dirByMod, err)) {
    if(errorOut != nullptr)
      *errorOut = std::move(err);
    return {};
    }
  return ordered;
  }

std::vector<std::filesystem::path> resolveModContentDirs(const std::filesystem::path& modsRoot,
                                                         const std::set<std::string>& disabledIds,
                                                         std::string& error,
                                                         const std::filesystem::path& rootGameDir) {
  std::vector<ModManifest> ordered;
  std::map<std::string, std::filesystem::path> dirByMod;
  if(!discoverMods(modsRoot, disabledIds, ordered, dirByMod, error, /*includeGames=*/false, rootGameDir))
    return {};

  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for(const auto& m : ordered) {
    if(m.kind == ModKind::Game)
      continue;
    const auto contentRoot = dirByMod.at(m.id) / "content";
    if(std::filesystem::is_directory(contentRoot, ec))
      out.push_back(contentRoot);
    }
  return out;
  }

std::vector<std::filesystem::path> resolveModDataDirs(const std::filesystem::path& modsRoot,
                                                      const std::set<std::string>& disabledIds,
                                                      std::string& error,
                                                      const std::filesystem::path& rootGameDir) {
  std::vector<ModManifest> ordered;
  std::map<std::string, std::filesystem::path> dirByMod;
  if(!discoverMods(modsRoot, disabledIds, ordered, dirByMod, error, /*includeGames=*/false, rootGameDir))
    return {};

  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for(const auto& m : ordered) {
    if(m.kind == ModKind::Game)
      continue;
    const auto dataRoot = dirByMod.at(m.id) / "data";
    if(std::filesystem::is_directory(dataRoot, ec))
      out.push_back(dataRoot);
    }
  return out;
  }

std::vector<std::filesystem::path> resolveModPackageDirs(const std::filesystem::path& modsRoot,
                                                         const std::set<std::string>& disabledIds,
                                                         std::string& error,
                                                         const std::filesystem::path& rootGameDir) {
  std::vector<ModManifest> ordered;
  std::map<std::string, std::filesystem::path> dirByMod;
  if(!discoverMods(modsRoot, disabledIds, ordered, dirByMod, error, /*includeGames=*/false, rootGameDir))
    return {};

  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for(const auto& m : ordered) {
    if(m.kind == ModKind::Game)
      continue;
    const auto& modRoot = dirByMod.at(m.id);
    if(std::filesystem::is_directory(modRoot, ec))
      out.push_back(modRoot);
    }
  return out;
  }

bool parseSavedModsJson(std::string_view savedManifestJson,
                        std::vector<SavedModEntry>& outMods,
                        std::string& error) {
  outMods.clear();
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(savedManifestJson.data(), savedManifestJson.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid saved mods/manifest.json";
    return false;
    }
  auto fmtIt = doc.FindMember("format");
  if(fmtIt == doc.MemberEnd() || !fmtIt->value.IsInt() ||
     fmtIt->value.GetInt() != ContentRegistry::ManifestFormat) {
    error = "Unsupported mods/manifest.json format";
    return false;
    }
  auto modsIt = doc.FindMember("mods");
  if(modsIt == doc.MemberEnd() || !modsIt->value.IsArray())
    return true;
  for(const auto& item : modsIt->value.GetArray()) {
    if(!item.IsObject())
      continue;
    auto idIt = item.FindMember("id");
    if(idIt == item.MemberEnd() || !idIt->value.IsString())
      continue;
    SavedModEntry entry;
    entry.id.assign(idIt->value.GetString(), idIt->value.GetStringLength());
    if(entry.id.empty())
      continue;
    if(auto vIt = item.FindMember("version"); vIt != item.MemberEnd() && vIt->value.IsString())
      entry.version.assign(vIt->value.GetString(), vIt->value.GetStringLength());
    if(auto sIt = item.FindMember("state_schema"); sIt != item.MemberEnd() && sIt->value.IsUint())
      entry.stateSchema = sIt->value.GetUint();
    outMods.push_back(std::move(entry));
    }
  return true;
  }

SaveModDiff compareSaveMods(const std::vector<SavedModEntry>& savedMods,
                            const std::vector<ModManifest>& activeMods) {
  SaveModDiff diff;
  diff.savedMods = savedMods;

  auto isRootGothicGame = [](std::string_view id) noexcept {
    return id == "base_gothic" || id == "gothic";
    };

  std::unordered_map<std::string_view, const ModManifest*> activeById;
  activeById.reserve(activeMods.size());
  for(const auto& m : activeMods) {
    if(!isRootGothicGame(m.id))
      activeById.emplace(m.id, &m);
    }

  std::set<std::string_view> savedIds;
  for(const auto& sm : savedMods) {
    if(isRootGothicGame(sm.id))
      continue;
    savedIds.insert(sm.id);
    const auto it = activeById.find(sm.id);
    if(it == activeById.end()) {
      diff.missingMods.push_back(sm);
      continue;
      }
    const auto* am = it->second;
    if(am->version != sm.version || am->stateSchema != sm.stateSchema) {
      ModVersionDiff ch;
      ch.id            = sm.id;
      ch.savedVersion  = sm.version;
      ch.activeVersion = am->version;
      ch.savedSchema   = sm.stateSchema;
      ch.activeSchema  = am->stateSchema;
      diff.changedMods.push_back(std::move(ch));
      }
    }

  for(const auto& am : activeMods) {
    if(!isRootGothicGame(am.id) && savedIds.count(am.id) == 0)
      diff.addedMods.push_back(SavedModEntry{am.id, am.version, am.stateSchema});
    }
  return diff;
  }

std::string itemCategoryLabel(const ItemRecord& rec) {
  if(rec.flags & ItemFlag::TWO_HANDED_SWORD)
    return "2H Sword";
  if(rec.flags & ItemFlag::TWO_HANDED_AXE)
    return "2H Axe";
  if(rec.flags & ItemFlag::SWORD)
    return "1H Sword";
  if(rec.flags & ItemFlag::AXE)
    return "1H Axe";
  if(rec.flags & ItemFlag::DAGGER)
    return "Dagger";
  if(rec.flags & ItemFlag::BOW)
    return "Bow";
  if(rec.flags & ItemFlag::CROSSBOW)
    return "Crossbow";
  if(rec.flags & ItemFlag::RING)
    return "Ring";
  if(rec.flags & ItemFlag::AMULET)
    return "Amulet";
  if(rec.flags & ItemFlag::BELT)
    return "Belt";
  for(uint32_t i = 0; i < DamageType::NUM; ++i) {
    if(rec.protection[i] > 0)
      return "Armor";
    }
  if(rec.mag_circle > 0)
    return "Magic";
  if(rec.nutrition > 0)
    return "Food";
  return {};
  }

std::vector<ItemStatRow> collectItemStatRows(const ItemArchetype& arch) {
  const auto& rec = arch.record;
  std::vector<ItemStatRow> rows;

  if(rec.damage_total > 0) {
    std::ostringstream breakdown;
    size_t parts = 0;
    for(uint32_t dt = 0; dt < DamageType::NUM; ++dt) {
      if(rec.damage[dt] <= 0)
        continue;
      if(const char* name = damageTypeName(dt)) {
        if(parts > 0)
          breakdown << ", ";
        breakdown << name << " " << rec.damage[dt];
        ++parts;
        }
      }
    std::string val = std::to_string(rec.damage_total);
    if(parts > 1)
      val += " (" + breakdown.str() + ")";
    rows.push_back(ItemStatRow{"Damage", std::move(val)});
    }

  if(rec.range > 0)
    rows.push_back(ItemStatRow{"Range", std::to_string(rec.range)});

  {
    std::ostringstream prot;
    size_t protParts = 0;
    for(uint32_t dt : {DamageType::EDGE, DamageType::BLUNT, DamageType::POINT, DamageType::FIRE, DamageType::MAGIC}) {
      if(rec.protection[dt] <= 0)
        continue;
      if(const char* name = damageTypeName(dt)) {
        if(protParts > 0)
          prot << ", ";
        prot << name << " +" << rec.protection[dt];
        ++protParts;
        }
      }
    if(protParts > 0)
      rows.push_back(ItemStatRow{"Protection", prot.str()});
  }

  for(uint32_t i = 0; i < ItemRecord::condition_count; ++i) {
    if(rec.cond_value[i] <= 0)
      continue;
    if(const char* label = reqAttributeLabel(rec.cond_atr[i]))
      rows.push_back(ItemStatRow{label, std::to_string(rec.cond_value[i])});
    }

  if(rec.mag_circle > 0)
    rows.push_back(ItemStatRow{"Circle", std::to_string(rec.mag_circle)});
  if(rec.nutrition > 0)
    rows.push_back(ItemStatRow{"Nutrition", "+" + std::to_string(rec.nutrition)});

  for(uint32_t i = 0; i < ItemRecord::text_count; ++i) {
    if(rec.text[i].empty())
      continue;
    if((rec.text[i] == "Damage" && rec.damage_total > 0) ||
       (rec.text[i] == "Value" && rec.value > 0))
      continue;
    rows.push_back(ItemStatRow{
      rec.text[i],
      rec.count[i] != 0 ? std::to_string(rec.count[i]) : std::string{},
    });
    }

  if(arch.defaultProps.has_value()) {
    for(const auto& [label, val] : arch.defaultProps->tooltipRows())
      rows.push_back(ItemStatRow{label, val});
    }

  if(rec.value > 0)
    rows.push_back(ItemStatRow{"Value", std::to_string(rec.value) + " gold"});

  return rows;
  }

uint32_t maxCraftableBatches(const RecipeDef& rec,
                             const IWorldAdapter& world,
                             EntityId crafter) {
  if(!rec.requiresTool.empty() && world.itemCount(crafter, rec.requiresTool) == 0)
    return 0;
  if(rec.ingredients.empty())
    return 1;
  uint64_t batches = std::numeric_limits<uint64_t>::max();
  for(const auto& ing : rec.ingredients) {
    if(ing.count == 0)
      continue;
    const size_t have = world.itemCount(crafter, ing.itemId, ing.minQuality, ing.minTemperature);
    batches = std::min<uint64_t>(batches, uint64_t(have / ing.count));
    if(batches == 0)
      return 0;
    }
  if(batches == std::numeric_limits<uint64_t>::max())
    return 1;
  return uint32_t(std::min<uint64_t>(batches, uint64_t(std::numeric_limits<uint32_t>::max())));
  }

bool isSafeModScriptPath(std::string_view relPath) {
  if(relPath.empty() || relPath.front() == '/' || relPath.find('\\') != std::string_view::npos)
    return false;
  if(relPath.find(':') != std::string_view::npos)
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
