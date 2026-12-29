#include "mod_upgrade.h"

#include "baseidentity.h"
#include "definitionjson.h"
#include "game/serialize.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "world/entitysimulation.h"
#include "world/worldobjects.h"
#include "worldentities.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace fs = std::filesystem;

namespace {

using WorldEntities::Requirements;

std::vector<uint8_t> readBytes(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if(!in)
    throw std::runtime_error("cannot read " + path.string());
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }

void writeNew(const fs::path& path, const std::vector<uint8_t>& bytes) {
  if(fs::exists(path))
    throw std::runtime_error(path.string() + " already exists");
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  if(!out.flush())
    throw std::runtime_error("cannot write " + path.string());
  }

std::string hashOf(const std::vector<uint8_t>& bytes) {
  return BaseImport::sha256({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
  }

// The mods of a directory, started and ready to load a save.
struct Session final {
  modkit::ContentRegistry  registry;
  modkit::ModHost          host;
  std::vector<std::string> missing;

  explicit Session(const fs::path& modsDir, const fs::path& game = {}) {
    if(!fs::is_directory(modsDir))
      throw std::runtime_error("no mod directory " + modsDir.string());
    std::vector<std::string> warnings;
    std::string              err;
    if(game.empty()) {
      registerDefaultStockPlaceholders(registry);
      if(!host.loadFromDirectory(modsDir, registry, warnings, err))
        throw std::runtime_error(err + "\nIf the mods need the game itself, name it with --game");
      }
    else if(!host.loadGamePackage(game, modsDir, registry, false, warnings, err))
      throw std::runtime_error(err);
    if(host.manifests().size() <= (game.empty() ? 0u : 1u))
      throw std::runtime_error("no mods in " + modsDir.string());
    }

  void load(const std::vector<uint8_t>& bytes) {
    Tempest::MemReader in(bytes);
    Serialize          archive(in);
    std::unordered_map<uint32_t,uint32_t> remap;
    std::string                           err;
    if(!host.load(archive, remap, missing, err))
      throw std::runtime_error(err);
    }

  std::vector<uint8_t> save(const Requirements& required) const {
    std::vector<uint8_t> bytes;
    {
      Tempest::MemWriter out(bytes);
      Serialize          archive(out);
      WorldEntities::saveRequirements(archive, required);
      host.save(archive);
    }
    return bytes;
    }
  };

std::string upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::toupper(c)); });
  return s;
  }

struct SavedMods final {
  Requirements                       required;
  std::string                        gameId;
  std::vector<modkit::SavedModEntry> mods;
  modkit::ModStateStore              state;
  std::map<std::string, Requirements> components; // by world, in upper case
  std::map<std::string, std::vector<std::string>> mobs; // usable objects of world records, by world in upper case

  explicit SavedMods(const std::vector<uint8_t>& bytes) {
    Tempest::MemReader in(bytes);
    Serialize          archive(in);
    required = WorldEntities::loadRequirements(archive);
    std::string json, err;
    if(!archive.setEntry("mods/manifest.json"))
      throw std::runtime_error("the save has no mods/manifest.json");
    archive.read(json);
    modkit::parseSavedGameId(json, gameId);
    std::vector<std::string> ids;
    if(!modkit::parseSavedModsJson(json, mods, err))
      throw std::runtime_error(err);
    for(const auto& m : mods)
      ids.push_back(m.id);
    if(!state.load(archive, ids, err))
      throw std::runtime_error(err);
    constexpr std::string_view Worlds = "worlds/", Components = "/components", EntityIds = "/entity-ids";
    for(const auto& name : archive.entryNames()) {
      const auto world = [&](std::string_view entry) {
        return upper(name.substr(Worlds.size(), name.size() - Worlds.size() - entry.size()));
        };
      if(name.starts_with(Worlds) && name.ends_with(Components))
        components[world(Components)] = WorldEntities::savedComponents(archive, name);
      if(name.starts_with(Worlds) && name.ends_with(EntityIds)) {
        auto& keys = mobs[world(EntityIds)];
        for(auto& key : WorldObjects::savedInteractives(archive, name))
          if(key.find("/authored/") == key.find('/'))
            keys.push_back(std::move(key));
        }
      }
    }

  bool isGame(const std::string& id) const { return id == gameId || id == "base_gothic" || id == "gothic"; }
  };

// What belongs to the game itself is not in the mod directory and cannot be compared here. A save names no owner of
// a resource, and only the original game keeps its own out of the save: `unknown` gets what may have been a mod's.
Requirements withoutGame(const SavedMods& saved, const Requirements& active, std::vector<std::string>& unknown) {
  auto out = saved.required;
  if(std::none_of(saved.mods.begin(), saved.mods.end(), [&](const auto& m) { return saved.isGame(m.id); }))
    return out;
  std::erase_if(out, [&](const auto& entry) {
    const auto slash = entry.first.find('/');
    const auto kind  = entry.first.substr(0, slash);
    const auto name  = entry.first.substr(slash + 1);
    if(kind == "package" || kind == "data")
      return saved.isGame(name);
    if(kind == "collision")
      return saved.isGame(std::string(modkit::ContentRegistry::namespaceOf(name)));
    if(active.contains(entry.first) || saved.gameId == "base_gothic")
      return false;
    unknown.push_back(entry.first);
    return true;
    });
  return out;
  }

enum class Placed : uint8_t { Yes, No, Unknown };

// Whether the entity a component is bound to is still in its world. What a prepared base places cannot change.
Placed findPlacement(const std::string& path, const Session& session, const fs::path& modsDir, const fs::path& game) {
  const auto slash = path.find('/');
  const auto world = path.substr(0, slash);
  const auto owner = path.substr(slash + 1, path.find('/', slash + 1) - slash - 1);
  const auto known = [&](const auto& rows) {
    return std::any_of(rows.begin(), rows.end(), [&](const auto& row) { return row.first.path == path; });
    };
  if(known(WorldEntities::packagePlacements(session.registry, world)) || known(WorldEntities::worldMobs(session.registry, world)))
    return Placed::Yes;
  if(owner == "base_gothic" || owner == "layer" || owner == "standalone")
    return Placed::Yes;
  // The files of a world may place entities under the name of any package.
  std::vector<fs::path> packages;
  for(const auto& entry : fs::directory_iterator(modsDir))
    packages.push_back(entry.path());
  if(!game.empty())
    packages.push_back(game);
  for(const auto& package : packages) {
    if(!fs::is_directory(package / "content" / "worlds"))
      continue;
    for(const auto& entry : fs::directory_iterator(package / "content" / "worlds")) {
      if(!fs::is_regular_file(entry.path() / "world.json") ||
         upper(entry.path().filename().string()) != upper(fs::path(world).stem().string()))
        continue;
      const auto doc = DefinitionJson::read(entry.path() / "world.json");
      if(!doc.HasMember("provider") || owner != DefinitionJson::string(doc["provider"]))
        continue;
      const auto placed = WorldEntities::readStandalone(entry.path(), owner);
      if(std::any_of(placed.begin(), placed.end(), [&](const auto& p) { return p.key.path == path; }))
        return Placed::Yes;
      }
    }
  const auto& mods      = session.host.manifests();
  const bool  installed = std::any_of(mods.begin(), mods.end(), [&](const auto& m) { return m.id == owner; });
  return installed || !game.empty() ? Placed::No : Placed::Unknown;
  }

// The game binds the components of a world again when it loads it, and they have no migration.
void checkComponents(const SavedMods& saved, const Session& session, const fs::path& modsDir, const fs::path& game,
                     UpgradeReport& report) {
  const bool withGame = !game.empty();
  const auto declared = WorldEntities::declaredComponents(session.host);
  if(saved.components.empty() && !declared.empty())
    report.lines.push_back("  [warn] the mods define components, and this save has no worlds to compare them with: "
                           "check a save of the game");
  const auto problem = [&](const std::string& key, const char* what) {
    if(withGame || !saved.isGame(std::string(modkit::ContentRegistry::namespaceOf(key))))
      report.problems.push_back("The game will not load this save: component " + key + what);
    };
  for(const auto& [world, was] : saved.components) {
    for(const auto& [key, value] : was) {
      const auto it = declared.find(key);
      if(it == declared.end())
        problem(key, " is gone after the update");
      else if(it->second != value)
        problem(key, " has another version, config, state, events or commands");
      else switch(findPlacement(key.substr(key.find(" on ") + 4), session, modsDir, game)) {
        case Placed::Yes:
          break;
        case Placed::No:
          problem(key, " has lost its entity: the update no longer places it in the world");
          break;
        case Placed::Unknown:
          report.lines.push_back("  [warn] component " + key + ": the mods do not place this entity. It belongs to the "
                                 "game, or the game will not load the save. Name the game with --game to know");
          break;
        }
      }
    for(const auto& [key, value] : declared) {
      const auto path = key.substr(key.find(" on ") + 4);
      if(upper(path.substr(0, path.find('/'))) == world && !was.contains(key))
        problem(key, " is new in a world the player has already visited");
      }
    }
  if(!report.problems.empty())
    report.problems.push_back("Components have no migration: an update must keep them as they were.");
  }

// The game refuses a save of a world whose record places other usable objects or lists them in another order.
void checkMobs(const SavedMods& saved, const Session& session, bool withGame, UpgradeReport& report) {
  for(const auto& [world, was] : saved.mobs) {
    std::vector<std::string> now;
    for(const auto& [key, mob] : WorldEntities::worldMobs(session.registry, world))
      now.push_back(key.path);
    if(was != now && std::ranges::is_permutation(was, now))
      report.problems.push_back("The game will not load this save: the update lists the mobs of " + world + " in another order");
    const bool known = withGame || session.registry.findWorldByFile(world) != nullptr;
    for(const auto& key : was) {
      if(std::ranges::find(now, key) != now.end())
        continue;
      if(known)
        report.problems.push_back("The game will not load this save: the update no longer places " + key);
      else
        report.lines.push_back("  [warn] the mods do not place " + key + ". It belongs to the game, or the game will not "
                               "load the save. Name the game with --game to know");
      }
    for(const auto& key : now)
      if(std::ranges::find(was, key) == was.end())
        report.problems.push_back("The game will not load this save: " + key + " is new in a world the player has already visited");
    }
  }

std::string text(const modkit::ItemPropValue& value) {
  struct Print final {
    std::string operator()(int64_t v) const            { return std::to_string(v); }
    std::string operator()(double v) const             { return std::to_string(v); }
    std::string operator()(bool v) const               { return v ? "true" : "false"; }
    std::string operator()(const std::string& v) const { return "\"" + v + "\""; }
    };
  return std::visit(Print{}, value);
  }

void describeState(const std::string& id, const modkit::ModStateStore& before, const modkit::ModStateStore& after,
                   std::vector<std::string>& lines) {
  static const modkit::ModStateStore::ModBucket Empty;
  const auto* a   = before.bucket(id);
  const auto* b   = after.bucket(id);
  const auto& was = a != nullptr ? a->values : Empty.values;
  const auto& now = b != nullptr ? b->values : Empty.values;
  std::set<std::string> keys;
  for(const auto& [key, value] : was)
    keys.insert(key);
  for(const auto& [key, value] : now)
    keys.insert(key);
  for(const auto& key : keys) {
    const auto from = before.get(id, key), to = after.get(id, key);
    if(from != to)
      lines.push_back("    " + key + ": " + (from ? text(*from) : "none") + " -> " + (to ? text(*to) : "none"));
    }
  }

void check(const std::vector<uint8_t>& original, const fs::path& modsDir, const fs::path& out, const fs::path& game,
           UpgradeReport& report) {
  auto&     lines = report.lines;
  SavedMods saved(original);
  lines.push_back("Mods of the save:");
  for(const auto& m : saved.mods)
    if(!saved.isGame(m.id))
      lines.push_back("  " + m.id + " " + m.version + ", state schema " + std::to_string(m.stateSchema));

  Session session(modsDir, game);
  std::set<std::string> migrations;
  const auto active = WorldEntities::packageRequirements(modsDir, game, &migrations);
  std::vector<std::string> unknown;
  try {
    WorldEntities::requireCompatible(game.empty() ? withoutGame(saved, active, unknown) : saved.required, active, migrations);
    }
  catch(const std::exception& e) {
    report.problems.push_back("The game will not load this save: " + std::string(e.what()));
    report.problems.push_back("An update that changes data or scripts keeps its major version, raises state_schema and "
                              "ships scripts/migrations.luau. World geometry and collisions must stay as they were.");
    return;
    }

  for(const auto& key : unknown)
    lines.push_back("  [warn] " + key + " of the save is not in the mods: it belongs to the game, or the update removed "
                    "it and the game will not load the save. Name the game with --game to know");
  checkComponents(saved, session, modsDir, game, report);
  checkMobs(saved, session, !game.empty(), report);
  if(!report.problems.empty())
    return;

  session.load(original);
  const auto& state = session.host.stateStore();
  const auto  diff  = modkit::compareSaveMods(saved.mods, session.host.manifests());
  lines.push_back("After the update:");
  for(const auto& m : diff.changedMods) {
    const bool migrated = saved.state.bucket(m.id) != nullptr && m.savedSchema < m.activeSchema;
    lines.push_back("  " + m.id + " " + m.savedVersion + " -> " + m.activeVersion + ", state schema " +
                    std::to_string(m.savedSchema) + " -> " + std::to_string(m.activeSchema) +
                    (migrated ? ", migrated" : ""));
    describeState(m.id, saved.state, state, lines);
    }
  for(const auto& m : diff.addedMods)
    lines.push_back("  " + m.id + " " + m.version + ", new");
  if(diff.changedMods.empty() && diff.addedMods.empty())
    lines.push_back("  nothing changed");
  for(const auto& id : session.missing) {
    const auto owner = std::string(modkit::ContentRegistry::namespaceOf(id));
    if(!saved.isGame(owner) && owner != "gothic")
      lines.push_back("  [warn] " + id + " of the save is gone: the player loses it");
    }

  const auto converted = session.save(active);
  Session again(modsDir, game);
  again.load(converted);
  for(const auto& m : session.host.manifests())
    if(again.host.stateStore().serializeModJson(m.id) != state.serializeModJson(m.id))
      report.problems.push_back(m.id + ": the second load of the converted save changes its state again");
  if(report.problems.empty())
    lines.push_back("Second load of the converted copy: state is the same, no migration ran again.");
  if(!out.empty())
    writeNew(out, converted);
  }

} // namespace

std::string UpgradeReport::text() const {
  std::string out;
  for(const auto& l : lines)
    out += l + "\n";
  for(const auto& p : problems)
    out += "[problem] " + p + "\n";
  return out + (ok ? "Upgrade check PASSED\n" : "Upgrade check FAILED\n");
  }

void writeStateSave(const fs::path& modsDir, const fs::path& save) {
  Session                      session(modsDir);
  modkit::HeadlessWorldAdapter world(session.registry);
  world.addActor("hero", true);
  session.host.dispatchWorldLoaded(world);
  for(const auto& s : session.host.statuses())
    if(s.faultCount != 0)
      throw std::runtime_error(s.id + ": " + s.lastError);
  writeNew(save, session.save(WorldEntities::packageRequirements(modsDir)));
  }

UpgradeReport checkModUpgrade(const fs::path& save, const fs::path& modsDir, const fs::path& out, const fs::path& game) {
  UpgradeReport report;
  try {
    if(!game.empty() && !fs::is_directory(game))
      throw std::runtime_error("no game directory " + game.string());
    const auto original = readBytes(save);
    try {
      check(original, modsDir, out, game, report);
      }
    catch(const std::exception& e) {
      report.problems.emplace_back(e.what());
      }
    if(readBytes(save) == original)
      report.lines.push_back("The save was not changed, sha256 " + hashOf(original));
    else
      report.problems.push_back("The save was changed during the check");
    }
  catch(const std::exception& e) {
    report.problems.emplace_back(e.what());
    }
  report.ok = report.problems.empty();
  return report;
  }

void registerDefaultStockPlaceholders(modkit::ContentRegistry& reg) {
  auto addStock = [&](std::string id, uint32_t fixedId, std::string name, int32_t value) {
    ItemRecord rec{};
    rec.name        = std::move(name);
    rec.description = rec.name;
    rec.value       = value;
    std::string err;
    reg.registerStockItem(std::move(id), fixedId, std::move(rec), err);
    };
  addStock("gothic:itmi_gold",       100u, "Gold",          1);
  addStock("gothic:itmiswordraw",    101u, "Raw Steel",     10);
  addStock("gothic:itmiswordrawhot", 102u, "Hot Raw Steel", 15);
  addStock("gothic:itmi_hammer",     103u, "Hammer",        20);
  addStock("gothic:itmi_nugget",     104u, "Magic Ore",     50);
  }
