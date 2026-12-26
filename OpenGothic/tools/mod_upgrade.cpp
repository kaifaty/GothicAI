#include "mod_upgrade.h"

#include "baseidentity.h"
#include "game/serialize.h"
#include "modkit/contentregistry.h"
#include "modkit/modcontent.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "world/entitysimulation.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <fstream>
#include <iterator>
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

  explicit Session(const fs::path& modsDir) {
    if(!fs::is_directory(modsDir))
      throw std::runtime_error("no mod directory " + modsDir.string());
    registerDefaultStockPlaceholders(registry);
    std::vector<std::string> warnings;
    std::string              err;
    if(!host.loadFromDirectory(modsDir, registry, warnings, err))
      throw std::runtime_error(err);
    if(host.manifests().empty())
      throw std::runtime_error("no mods in " + modsDir.string());
    for(const auto& s : host.statuses())
      if(s.faultCount != 0 || !s.lastError.empty())
        throw std::runtime_error(s.id + ": " + s.lastError);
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

struct SavedMods final {
  Requirements                       required;
  std::string                        gameId;
  std::vector<modkit::SavedModEntry> mods;
  modkit::ModStateStore              state;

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
    }

  bool isGame(const std::string& id) const { return id == gameId || id == "base_gothic" || id == "gothic"; }
  };

// What belongs to the game itself is not in the mod directory and cannot be compared here.
Requirements withoutGame(const SavedMods& saved, const Requirements& active) {
  auto out = saved.required;
  if(std::none_of(saved.mods.begin(), saved.mods.end(), [&](const auto& m) { return saved.isGame(m.id); }))
    return out;
  std::erase_if(out, [&](const auto& entry) {
    const auto slash = entry.first.find('/');
    const auto kind  = entry.first.substr(0, slash);
    if(kind == "package" || kind == "data")
      return saved.isGame(entry.first.substr(slash + 1));
    return !active.contains(entry.first);
    });
  return out;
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

void check(const std::vector<uint8_t>& original, const fs::path& modsDir, const fs::path& out, UpgradeReport& report) {
  auto&     lines = report.lines;
  SavedMods saved(original);
  lines.push_back("Mods of the save:");
  for(const auto& m : saved.mods)
    if(!saved.isGame(m.id))
      lines.push_back("  " + m.id + " " + m.version + ", state schema " + std::to_string(m.stateSchema));

  Session session(modsDir);
  std::set<std::string> migrations;
  const auto active = WorldEntities::packageRequirements(modsDir, {}, &migrations);
  try {
    WorldEntities::requireCompatible(withoutGame(saved, active), active, migrations);
    }
  catch(const std::exception& e) {
    report.problems.push_back("The game will not load this save: " + std::string(e.what()));
    report.problems.push_back("An update that changes data or scripts keeps its major version, raises state_schema and "
                              "ships scripts/migrations.luau. World geometry and collisions must stay as they were.");
    return;
    }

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
  Session again(modsDir);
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

UpgradeReport checkModUpgrade(const fs::path& save, const fs::path& modsDir, const fs::path& out) {
  UpgradeReport report;
  try {
    const auto original = readBytes(save);
    try {
      check(original, modsDir, out, report);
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
