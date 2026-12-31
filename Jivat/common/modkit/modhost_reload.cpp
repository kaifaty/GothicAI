#include "modhost.h"
#include "modcontent.h"
#include "modhost_internal.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>

namespace fs = std::filesystem;

namespace modkit {

struct ModHost::ReloadPlan final {
  struct SchemaChange final {
    std::string modId;
    uint32_t    from = 0;
    uint32_t    to   = 0;
    };
  struct ScriptError final {
    std::string modId;
    std::string file;
    std::string error;
    };

  std::vector<ModManifest>                 manifests;
  std::map<std::string, fs::path>          dirs;
  std::string                              gameId;
  fs::path                                 gamePath;
  std::string                              aiPackRel;
  ContentRegistry                          staged;
  std::vector<std::unique_ptr<ModRuntime>> mods;
  fs::file_time_type                       startedAt{};

  bool                                     discovered = false;
  bool                                     populated  = false;
  std::string                              loadError;
  ReloadRecord                             record;
  DataReloadResult                         data;
  std::vector<SchemaChange>                schemas;
  std::vector<ScriptError>                 scriptErrors;

  std::string                              report;   // the first rejection
  bool                                     requiresFullReload = false;
  };

namespace {

bool readFile(const fs::path& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if(!in)
    return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return !in.bad();
  }

bool sameId(const std::string& a, const std::string& b) {
  return a == b || (!a.empty() && ContentRegistry::canonicalAliasId(a) == b);
  }

const ReloadDefinition* findDefinition(const std::vector<ReloadDefinition>& defs, ReloadDomain domain,
                                       const std::string& id) {
  const auto it = std::find_if(defs.begin(), defs.end(), [&](const ReloadDefinition& d) {
    return d.domain == domain && sameId(d.id, id);
    });
  return it == defs.end() ? nullptr : &*it;
  }

// Did this file's edit change what it says about the entity?
bool touches(const ReloadSource* before, const ReloadSource* after, ReloadDomain domain, const std::string& id) {
  const auto* was = before ? findDefinition(before->defines, domain, id) : nullptr;
  const auto* now = after  ? findDefinition(after->defines,  domain, id) : nullptr;
  if((was == nullptr) != (now == nullptr) || (was != nullptr && !was->sameStructure(*now)))
    return true;
  return (before && findDefinition(before->patches, domain, id)) ||
         (after  && findDefinition(after->patches,  domain, id));
  }

std::vector<std::string> quotedNames(std::string_view text) {
  std::vector<std::string> out;
  for(size_t from = text.find('\''); from != std::string_view::npos;) {
    const size_t to = text.find('\'', from + 1);
    if(to == std::string_view::npos)
      break;
    if(to > from + 1)
      out.emplace_back(text.substr(from + 1, to - from - 1));
    from = text.find('\'', to + 1);
    }
  return out;
  }

// Files the game re-reads by their place, listed in mod.json or not, after the host has accepted the data.
bool isLiveTable(const fs::path& rel) {
  if(rel.extension() != ".json")
    return false;
  const auto dir  = rel.parent_path().generic_string();
  const auto name = rel.filename();
  if(dir == "content/sfx.d" || dir == "content/music.d" || dir == "content/vfx.d" || dir == "content/particles.d")
    return true;
  if(name == "cameras.json" || name == "fight_ai.json")
    return dir.empty() || dir == "data" || dir == "content";
  return dir == "data" && (name == "strings.json" || name == "sfx.json" || name == "music.json" ||
                           name == "visualfx.json" || name == "particles.json");
  }

std::string_view liveReason(std::string_view file, const ModManifest* manifest) {
  if(file == "mod.json")
    return "the manifest is read again";
  if(manifest != nullptr) {
    const auto has = [&](const std::vector<std::string>& list) {
      return std::find(list.begin(), list.end(), file) != list.end();
      };
    if(has(manifest->uiFiles))
      return "UI layouts are replaced";
    if(has(manifest->patchFiles))
      return "patches are applied again to fresh data";
    if(has(manifest->dataFiles) || (manifest->game && manifest->game->rulesFile == file))
      return "records are replaced, object ids stay";
    }
  if(file.ends_with(".luau"))
    return "scripts restart, saved mod state stays";
  return "the file is read again";
  }

} // namespace

namespace detail {

void notePatches(const std::vector<PatchProvenanceRecord>& history, size_t from, std::vector<ReloadDefinition>& out) {
  for(size_t i = from; i < history.size(); ++i) {
    const auto& rec = history[i];
    const bool  all = rec.field == "*";
    std::optional<ReloadDomain> domain;
    if(rec.domain == "worlds" && (all || rec.field == "world_file" || rec.field == "content_dir"))
      domain = ReloadDomain::World;
    else if(rec.domain == "items" && (all || rec.field == "effects" || rec.field.find("equip") != std::string::npos ||
                                      rec.field.find("armor_set") != std::string::npos ||
                                      rec.field.find("item_set") != std::string::npos))
      domain = ReloadDomain::Item;
    else if(rec.domain == "npcs" && all)
      domain = ReloadDomain::Npc;
    else if(rec.domain == "spells" && all)
      domain = ReloadDomain::Spell;
    if(domain)
      out.push_back(ReloadDefinition{*domain, rec.targetId, {}, nullptr});
    }
  }

} // namespace detail

bool ModHost::prepareReload(const ContentRegistry& registry, const fs::path& modsRoot,
                            std::vector<std::string>& warnings, ReloadPlan& plan, bool collectAll) {
  plan.startedAt = fs::file_time_type::clock::now();
  const auto failLoad = [&plan](const std::string& err) {
    plan.loadError = err;
    plan.report    = "Reload data failed: " + err;
    return false;
    };

  std::string err;
  const auto disabledIds = disabledModIdsFromEnv();
  if(!activeGamePath.empty()) {
    ModManifest gameManifest;
    fs::path resolvedGameDir;
    if(!resolveStandaloneGame(activeGamePath.string(), {}, gameManifest, resolvedGameDir, err))
      return failLoad(err);
    if(!discoverMods(modsRoot, disabledIds, plan.manifests, plan.dirs, err,
                     /*includeGames=*/false, resolvedGameDir))
      return failLoad(err);
    if(plan.manifests.empty()) {
      plan.dirs[gameManifest.id] = resolvedGameDir;
      plan.manifests.push_back(gameManifest);
      }
    plan.gameId   = gameManifest.id;
    plan.gamePath = resolvedGameDir;
    if(gameManifest.game && !gameManifest.game->aiPack.empty())
      plan.aiPackRel = gameManifest.game->aiPack;
    }
  else if(!discoverMods(modsRoot, disabledIds, plan.manifests, plan.dirs, err))
    return failLoad(err);
  plan.discovered = true;

  if(!plan.manifests.empty()) {
    if(!populateRegistryFromManifests(plan.manifests, plan.dirs, plan.staged,
                                      activeGamePath.empty(), warnings, err, &plan.record))
      return failLoad(err);
    } else {
    if(activeGamePath.empty())
      plan.staged.registerStockBase();
    if(!plan.staged.freeze(err))
      return failLoad(err);
    }
  plan.populated = true;

  if(!registry.prepareReloadPreservingRuntimeIds(plan.staged, plan.data)) {
    plan.requiresFullReload = plan.data.requiresFullReload;
    plan.report = "Reload data rejected: " + plan.data.error;
    if(!collectAll)
      return false;
    }

  // Reject state_schema changes on hot data reload rather than relabeling preserved state without migration.
  for(const auto& m : plan.manifests) {
    const auto* bucket = state.bucket(m.id);
    if(bucket == nullptr || bucket->schema == m.stateSchema)
      continue;
    plan.requiresFullReload = true;
    plan.schemas.push_back(ReloadPlan::SchemaChange{m.id, bucket->schema, m.stateSchema});
    if(plan.report.empty())
      plan.report = "Reload data rejected: mod '" + m.id + "' changed state_schema (" +
                    std::to_string(bucket->schema) + " -> " + std::to_string(m.stateSchema) +
                    "); run 'mod reload --full' or reload save to run migrations.";
    if(!collectAll)
      return false;
    }

  // Preserve per-mod enabled flags & fault counts across data+script reload.
  std::unordered_map<std::string, std::pair<bool, uint32_t>> prevState;
  for(const auto& m : mods)
    prevState[m->manifest.id] = {m->enabled, m->faultCount};

  // Compile & load all next scripts against `staged` before anything of the live session is replaced.
  const ModStateStore                         savedState = state;
  const detail::ScopeValue<ContentRegistry*>  target(activeRegistry, &plan.staged);
  // Initialize declared schemas for newly added mods before script init writes to ModState (rolled back on failure).
  for(const auto& m : plan.manifests) {
    if(state.bucket(m.id) == nullptr)
      state.setSchema(m.id, m.stateSchema);
    }

  plan.mods.reserve(plan.manifests.size());
  for(const auto& m : plan.manifests) {
    auto rt = std::make_unique<ModRuntime>();
    rt->manifest         = m;
    rt->rootDir          = plan.dirs.at(m.id);
    rt->host             = this;
    if(auto it = prevState.find(m.id); it != prevState.end()) {
      rt->enabled    = it->second.first;
      rt->faultCount = it->second.second;
      }

    std::string sErr;
    if(!loadModScripts(*rt, rt->rootDir, sErr)) {
      rt->lastError = sErr;
      plan.scriptErrors.push_back(ReloadPlan::ScriptError{
        m.id, rt->sources.empty() ? std::string("mod.json") : rt->sources.back().file, sErr});
      closeModLua(*rt);
      }
    plan.mods.push_back(std::move(rt));
    }

  if(!plan.scriptErrors.empty() && plan.report.empty()) {
    plan.report = "Reload data rolled back due to " + std::to_string(plan.scriptErrors.size()) +
                  " script error(s); live data & scripts unchanged.\n";
    for(const auto& e : plan.scriptErrors)
      plan.report += e.modId + ": " + e.error + "\n";
    }
  if(plan.report.empty())
    return true;

  for(auto& rt : plan.mods)
    closeModLua(*rt);
  state = savedState;
  return false;
  }

bool ModHost::reloadData(ContentRegistry& registry,
                         const fs::path& modsRoot,
                         std::vector<std::string>& warnings,
                         std::string& report,
                         bool* requiresFullReload) {
  if(requiresFullReload != nullptr)
    *requiresFullReload = false;
  if(currentMod != nullptr) {
    report = "Cannot reload data while a mod script call is active";
    return false;
    }
  ReloadPlan plan;
  const bool ready = prepareReload(registry, modsRoot, warnings, plan, /*collectAll=*/false);
  if(requiresFullReload != nullptr)
    *requiresFullReload = plan.requiresFullReload;
  if(!ready) {
    report = plan.report;
    return false;
    }

  // Commit staged registry, manifests, and Luau runtimes atomically.
  registry         = std::move(plan.staged);
  activeRegistry   = &registry;
  invalidateZoneCache();
  orderedManifests = std::move(plan.manifests);
  gameId           = std::move(plan.gameId);
  activeGamePath   = std::move(plan.gamePath);
  activeAiPackRel  = std::move(plan.aiPackRel);
  loadedSources    = std::move(plan.record.sources);
  dataLoadedAt     = plan.startedAt;

  ++runtimeEpoch;
  for(auto& oldMod : mods)
    closeModLua(*oldMod);
  mods = std::move(plan.mods);

  rebuildFastFlags();
  if(scriptsReloadedCb)
    scriptsReloadedCb();

  std::ostringstream oss;
  oss << "Reloaded data & scripts (" << mods.size() << "/" << orderedManifests.size() << " mod(s), "
      << plan.data.preservedItems << " items / " << plan.data.preservedNpcs
      << " npcs / " << plan.data.preservedSpells << " spells preserved, "
      << registry.patchHistory().size() << " patch edit(s), "
      << registry.patchConflicts().size() << " conflict(s); ModState preserved)";
  if(!activeAiPackDir().empty() || !aiOverlayDirs().empty())
    oss << "\nNote: ai/*.json WorldPack changes require AI session reconnect or 'mod reload --full'.";
  report = oss.str();
  return true;
  }

ReloadPreview ModHost::previewReload(const ContentRegistry& registry, const fs::path& modsRoot) {
  // Script init may write ModState, log and take timer ids. The trial runs without a world and is rolled back.
  const ModStateStore savedState    = state;
  const auto          savedLog      = logLines;
  const auto          savedTimerId  = nextTimerId;
  const auto          savedBindings = bindingsVersion;
  const detail::ScopeValue<IWorldAdapter*> noWorld(currentWorld, nullptr);

  std::vector<std::string> warnings;
  ReloadPlan    plan;
  ReloadPreview out;
  out.accepted           = prepareReload(registry, modsRoot, warnings, plan, /*collectAll=*/true);
  out.requiresFullReload = plan.requiresFullReload;
  out.loaderReport       = plan.report;
  out.files              = explainReload(modsRoot, plan);

  for(auto& rt : plan.mods)
    closeModLua(*rt);
  state           = savedState;
  logLines        = savedLog;
  nextTimerId     = savedTimerId;
  bindingsVersion = savedBindings;
  return out;
  }

std::vector<ReloadFile> ModHost::explainReload(const fs::path& modsRoot, const ReloadPlan& plan) const {
  using Key = std::pair<std::string, std::string>;

  struct Entry final {
    const ReloadSource* before = nullptr;
    const ReloadSource* after  = nullptr;
    bool                read   = false;  // the loader got to this file
    ReloadFile          row;
    };
  std::vector<Entry>           entries;
  std::map<Key, size_t>        index;
  std::vector<ReloadSource>    unread;
  std::map<std::string, const ModManifest*> manifestById;

  const auto entry = [&](const ReloadSource& s) -> Entry& {
    const auto [it, added] = index.emplace(Key{s.modId, s.file}, entries.size());
    if(added) {
      entries.emplace_back();
      entries.back().row.modId = s.modId;
      entries.back().row.file  = s.file;
      }
    entries[it->second].row.path = s.path;
    return entries[it->second];
    };

  // 1. The files of the running session and the files on disk.
  for(const auto& s : loadedSources)
    entry(s).before = &s;
  for(const auto& m : mods)
    for(const auto& s : m->sources)
      entry(s).before = &s;
  for(const auto& s : plan.record.sources) {
    auto& e = entry(s);
    e.after = &s;
    e.read  = true;
    }
  for(const auto& m : plan.mods)
    for(const auto& s : m->sources) {
      auto& e = entry(s);
      e.after = &s;
      e.read  = true;
      }

  // The loader stops at the first unreadable file. The rest is still compared with the running session.
  const auto& manifests = plan.discovered ? plan.manifests : orderedManifests;
  std::map<std::string, fs::path> dirs = plan.discovered ? plan.dirs : std::map<std::string, fs::path>{};
  if(!plan.discovered)
    for(const auto& m : mods)
      dirs[m->manifest.id] = m->rootDir;
  const auto addUnread = [&](const std::string& modId, const std::string& file, const fs::path& path) {
    if(const auto it = index.find(Key{modId, file}); it != index.end() && entries[it->second].after != nullptr)
      return;
    std::string text;
    if(readFile(path, text))
      unread.push_back(ReloadSource{modId, file, path, detail::sourceHash(text), {}, {}});
    };
  for(const auto& m : manifests) {
    manifestById[m.id] = &m;
    const auto dirIt = dirs.find(m.id);
    if(dirIt == dirs.end())
      continue;
    const auto& dir = dirIt->second;
    addUnread(m.id, "mod.json", dir / "mod.json");
    for(const auto* list : {&m.dataFiles, &m.uiFiles, &m.patchFiles})
      for(const auto& file : *list)
        addUnread(m.id, file, dir / file);
    if(m.game && !m.game->rulesFile.empty())
      addUnread(m.id, m.game->rulesFile, dir / m.game->rulesFile);
    std::vector<fs::path> scripts;
    std::string           err;
    if(resolveModScriptPaths(dir, m, scripts, err))
      for(const auto& script : scripts)
        addUnread(m.id, script.lexically_relative(dir).generic_string(), script);
    }
  // The engine's own UI has no manifest among the packages.
  if(!plan.populated)
    for(const auto& s : loadedSources)
      if(dirs.count(s.modId) == 0)
        addUnread(s.modId, s.file, s.path);
  std::vector<std::string> badManifests;
  if(!plan.discovered) {
    // A broken manifest hides its package, so look at the folders themselves.
    std::vector<fs::path> packages;
    std::error_code       ec;
    for(const auto& [id, dir] : dirs)
      packages.push_back(dir);
    if(!modsRoot.empty())
      for(fs::directory_iterator it(modsRoot, ec), end; !ec && it != end; it.increment(ec))
        packages.push_back(it->path());
    std::sort(packages.begin(), packages.end());
    packages.erase(std::unique(packages.begin(), packages.end()), packages.end());
    for(const auto& dir : packages) {
      const auto known = std::find_if(dirs.begin(), dirs.end(), [&](const auto& d) {
        std::error_code same;
        return d.second == dir || fs::equivalent(d.second, dir, same);
        });
      std::string text, err;
      if(!readFile(dir / "mod.json", text))
        continue;
      ModManifest parsed;
      const bool  valid = ContentRegistry::parseManifestJson(text, parsed, err);
      // Other games and disabled mods in the folder take no part in the load.
      if(known == dirs.end() && valid &&
         (parsed.kind == ModKind::Game || disabledModIdsFromEnv().count(parsed.id) != 0))
        continue;
      const std::string id = known != dirs.end() ? known->first : dir.filename().generic_string();
      if(!valid && err == plan.loadError)
        badManifests.push_back(id);
      else if(!valid && known == dirs.end())
        continue;
      addUnread(id, "mod.json", dir / "mod.json");
      }
    }
  for(const auto& s : unread)
    entry(s).after = &s;

  // 2. What changed, and what applies unless something below says otherwise.
  const bool halted = !plan.populated;
  for(auto& e : entries) {
    std::error_code ec;
    const bool onDisk = fs::exists(e.row.path, ec);
    if(e.before == nullptr)
      e.row.change = onDisk ? "added" : "missing";
    else if(e.after == nullptr || !onDisk)
      e.row.change = onDisk ? "unlisted" : "removed";
    else
      e.row.change = e.before->hash == e.after->hash ? "unchanged" : "changed";

    if(halted) {
      e.row.decision = ReloadDecision::Unchecked;
      e.row.reason   = "the loader stopped at an error before it could compare this file";
      }
    else if(e.row.change == "unlisted" || e.row.change == "removed") {
      e.row.reason = e.row.file.ends_with(".luau") ? "the script stops running" : "its records are dropped";
      if(e.row.change == "unlisted")
        e.row.reason = "no longer loaded: " + e.row.reason;
      }
    else {
      const auto m = manifestById.find(e.row.modId);
      e.row.reason = liveReason(e.row.file, m != manifestById.end() ? m->second : nullptr);
      }
    }

  // 3. What stands in the way, attached to the edit that causes it.
  const auto block = [](ReloadFile& row, ReloadDecision decision, const std::string& reason) {
    constexpr size_t MaxReasons = 3;
    if(!row.blocks) {
      row.decision = decision;
      row.reason   = reason;
      }
    else {
      row.decision = decision == ReloadDecision::Fix ||
                     (decision == ReloadDecision::Migrate && row.decision == ReloadDecision::Full)
                       ? decision : row.decision;
      size_t listed = 1;
      for(size_t at = row.reason.find("; also: "); at != std::string::npos; at = row.reason.find("; also: ", at + 1))
        ++listed;
      if(listed < MaxReasons)
        row.reason += "; also: " + reason;
      else if(!row.reason.ends_with("; and more"))
        row.reason += "; and more";
      }
    row.blocks = true;
    };
  const auto blockFile = [&](const std::string& modId, const std::string& file, ReloadDecision decision,
                             const std::string& reason) {
    const auto it = index.find(Key{modId, file});
    if(it == index.end())
      return false;
    block(entries[it->second].row, decision, reason);
    return true;
    };
  const auto changed = [](const Entry& e) { return e.row.change != "unchanged"; };

  if(!plan.discovered) {
    for(const auto& id : badManifests)
      blockFile(id, "mod.json", ReloadDecision::Fix, plan.loadError);
    // Every manifest is readable on its own: they disagree with each other.
    if(badManifests.empty())
      for(auto& e : entries)
        if(e.row.file == "mod.json" && changed(e))
          block(e.row, ReloadDecision::Fix, plan.loadError);
    }
  else if(!plan.populated && !plan.record.read) {
    if(!plan.record.sources.empty())
      blockFile(plan.record.sources.back().modId, plan.record.sources.back().file, ReloadDecision::Fix, plan.loadError);
    }
  else if(!plan.populated) {
    // Each file is readable, but together they refer to something missing: find who dropped or mentions it.
    const auto names = quotedNames(plan.loadError);
    std::vector<Entry*> dropped, mentions, all;
    for(auto& e : entries) {
      if(!changed(e))
        continue;
      all.push_back(&e);
      std::string text;
      if(e.after != nullptr)
        readFile(e.row.path, text);
      bool drops = false, mentioned = false;
      for(const auto& name : names) {
        for(const auto domain : {ReloadDomain::World, ReloadDomain::Item, ReloadDomain::Npc, ReloadDomain::Spell})
          drops = drops || (e.before && findDefinition(e.before->defines, domain, name) &&
                            !(e.after && findDefinition(e.after->defines, domain, name)));
        mentioned = mentioned || text.find("\"" + name + "\"") != std::string::npos;
        }
      if(drops)
        dropped.push_back(&e);
      if(mentioned)
        mentions.push_back(&e);
      }
    for(auto* e : !dropped.empty() ? dropped : !mentions.empty() ? mentions : all)
      block(e->row, ReloadDecision::Fix, plan.loadError);
    }

  for(const auto& issue : plan.data.issues)
    for(auto& e : entries)
      if(changed(e) && touches(e.before, e.after, issue.domain, issue.id))
        block(e.row, ReloadDecision::Full, issue.reason);
  for(const auto& s : plan.schemas) {
    const auto  dir = dirs.find(s.modId);
    std::error_code ec;
    const bool  has = dir != dirs.end() && fs::is_regular_file(dir->second / "scripts" / "migrations.luau", ec);
    blockFile(s.modId, "mod.json", ReloadDecision::Migrate,
              "state_schema " + std::to_string(s.from) + " -> " + std::to_string(s.to) +
              " needs a migration, a hot reload does not run it. Save, then load that save: " +
              (has ? "scripts/migrations.luau converts the state"
                   : "scripts/migrations.luau is missing, so the old values stay as they are") +
              ". 'mod reload --full' starts a new session instead");
    }
  for(const auto& e : plan.scriptErrors)
    blockFile(e.modId, e.file, ReloadDecision::Fix, e.error);

  std::vector<ReloadFile> out;
  const bool rejected = !plan.report.empty();
  for(auto& e : entries) {
    if(!changed(e) && !e.row.blocks)
      continue;
    if(rejected && !e.row.blocks && e.row.decision == ReloadDecision::Data)
      e.row.reason += ", once the blocking edits are resolved";
    out.push_back(std::move(e.row));
    }

  // 4. Files the reload does not read. Their contents were never kept, so the time of the edit decides.
  for(const auto& [modId, dir] : dirs) {
    const auto live = std::find_if(mods.begin(), mods.end(),
                                   [&id = modId](const auto& m) { return m->manifest.id == id; });
    const bool fresh = live == mods.end();
    const auto manifest = manifestById.find(modId);
    fs::path aiDir = "ai";
    if(manifest != manifestById.end() && manifest->second->game && !manifest->second->game->aiPack.empty())
      aiDir = fs::path(manifest->second->game->aiPack).lexically_normal();

    const auto visit = [&](const fs::directory_entry& file) {
      std::error_code ec;
      if(!file.is_regular_file(ec) || ec)
        return;
      const auto rel     = file.path().lexically_relative(dir);
      const auto relText = rel.generic_string();
      if(index.count(Key{modId, relText}) != 0)
        return;
      const bool asset   = *rel.begin() == "content";
      const bool table   = isLiveTable(rel);
      const bool ai      = rel.lexically_relative(aiDir).generic_string().rfind("..", 0) != 0 && rel.extension() == ".json";
      // A data reload reads neither the assets nor the AI pack, so their edits stay pending.
      const auto since   = (asset && !table) || ai ? assetsLoadedAt : dataLoadedAt;
      const auto written = file.last_write_time(ec);
      if(ec || (!fresh && written <= since))
        return;

      ReloadFile row;
      row.modId  = modId;
      row.file   = relText;
      row.path   = file.path();
      row.change = fresh ? "added" : "changed";
      if(ai) {
        row.decision = ReloadDecision::Full;
        row.reason   = "the AI session reads it when it connects; reconnect it after the edit or run 'mod reload --full'";
        }
      else if(table) {
        row.decision = rejected ? ReloadDecision::Unchecked : ReloadDecision::Data;
        row.reason   = rejected ? "read after the data is accepted" : "audio, effect, camera and fight tables and UI strings are read again";
        }
      else if(asset) {
        row.decision = ReloadDecision::Full;
        row.reason   = "assets stay cached until 'mod reload --full'";
        }
      else if(relText == "scripts/migrations.luau") {
        row.decision = ReloadDecision::Unused;
        row.reason   = "runs when a save with an older state_schema is loaded";
        }
      else {
        row.decision = ReloadDecision::Unused;
        row.reason   = "not listed in mod.json, the loader does not read it";
        }
      out.push_back(std::move(row));
      };

    std::error_code ec;
    for(fs::directory_iterator top(dir, ec), end; !ec && top != end; top.increment(ec)) {
      if(top->path().filename().generic_string().starts_with('.'))
        continue;
      std::error_code sub;
      if(!top->is_directory(sub)) {
        visit(*top);
        continue;
        }
      for(fs::recursive_directory_iterator it(top->path(), sub), last; !sub && it != last; it.increment(sub)) {
        if(it->path().filename().generic_string().starts_with('.')) {
          it.disable_recursion_pending();
          continue;
          }
        visit(*it);
        }
      }
    }

  std::stable_sort(out.begin(), out.end(), [](const ReloadFile& a, const ReloadFile& b) {
    if(a.blocks != b.blocks)
      return a.blocks;
    return std::pair(a.modId, a.file) < std::pair(b.modId, b.file);
    });
  return out;
  }

} // namespace modkit
