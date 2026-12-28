#include "modbridge.h"

#include "game/gamehost.h"
#include "jsonwriter.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/modnarrative.h"
#include "world/world.h"

#include <filesystem>
#include <set>

namespace ModBridge {

namespace {

bool hasAiPackJsonFile(const std::filesystem::path& dir) {
  std::error_code ec;
  if(!std::filesystem::is_directory(dir, ec) || ec)
    return false;
  for(std::filesystem::directory_iterator it(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
    std::error_code entryEc;
    if(it->is_regular_file(entryEc) && !entryEc && it->path().extension() == ".json")
      return true;
    }
  return false;
  }

} // namespace

void appendHelloWorldPack(JsonWriter& writer, const World* world) {
  const auto& host = GameHost::inst();
  const modkit::ModHost* mh = (world != nullptr) ? world->modHost() : nullptr;
  if(mh == nullptr)
    mh = host.activeModHost();

  std::string gameId;
  std::string aiPack;
  std::error_code ec;

  if(mh != nullptr) {
    if(!mh->activeGameId().empty())
      gameId = std::string(mh->activeGameId());
    if(const auto dir = mh->activeAiPackDir(); !dir.empty())
      aiPack = dir.string();
    }

  if(const auto* manifest = host.standaloneGameManifest()) {
    if(gameId.empty())
      gameId = manifest->id;
    if(aiPack.empty()) {
      const auto& gameDir = host.standaloneGameDir();
      if(!gameDir.empty()) {
        const std::string rel = (manifest->game && !manifest->game->aiPack.empty())
                                  ? manifest->game->aiPack
                                  : std::string("ai");
        std::filesystem::path candidate(rel);
        if(candidate.is_relative())
          candidate = gameDir / candidate;
        if(hasAiPackJsonFile(candidate))
          aiPack = candidate.lexically_normal().string();
        }
      }
    }

  writer.str("game_id", gameId)
        .str("ai_pack", aiPack)
        .array("ai_overlays");
  if(mh != nullptr) {
    for(const auto& dir : mh->aiOverlayDirs())
      writer.item(dir.lexically_normal().string());
    }
  writer.endArray();
  }

std::string buildCatalogJson(const World& world) {
  const auto* mh = world.modHost();
  if(mh == nullptr || !mh->hasMods())
    return {};

  const auto& reg   = world.contentRegistry();
  const auto& state = mh->stateStore();

  JsonWriter j("mod_catalog");

  j.array("mods");
  for(const auto& m : mh->manifests()) {
    j.object()
       .str("id", m.id)
       .str("version", m.version)
     .end();
    }
  j.endArray();

  j.array("items");
  for(const auto& [id, arch] : reg.items()) {
    if(arch.runtimeId < modkit::ContentRegistry::ModItemIdBase)
      continue;
    j.object()
       .str("id", arch.id)
       .str("name", arch.record.name)
       .str("description", arch.record.description)
       .integer("value", arch.record.value)
       .integer("damage_total", arch.record.damage_total)
       .array("ai_tags");
    for(const auto& tag : arch.aiTags)
      j.item(tag);
    j.endArray().end();
    }
  j.endArray();

  j.array("recipes");
  for(const auto& [id, rec] : reg.recipes()) {
    j.object()
       .str("id", rec.id)
       .str("title", rec.title)
       .str("station_scheme", rec.stationScheme)
       .array("outputs");
    for(const auto& out : rec.outputs)
      j.item(out.itemId);
    j.endArray().end();
    }
  j.endArray();

  j.array("quests");
  std::set<std::string> emittedQuests;
  for(const auto& [id, q] : state.quests()) {
    emittedQuests.insert(id);
    std::string summary;
    if(const auto* def = reg.findQuest(id))
      summary = def->summary;
    j.object()
       .str("id", q.id)
       .str("title", q.title)
       .str("status", modkit::questStatusName(q.status))
       .str("summary", summary)
       .array("entries");
    for(const auto& e : q.entries)
      j.item(e);
    j.endArray().end();
    }
  for(const auto& [id, def] : reg.quests()) {
    if(emittedQuests.find(id) != emittedQuests.end())
      continue;
    j.object()
       .str("id", def.id)
       .str("title", def.title)
       .str("status", "none")
       .str("summary", def.summary)
       .array("entries")
       .endArray()
     .end();
    }
  j.endArray();

  j.array("factions");
  std::set<std::string> emittedFactions;
  for(const auto& [id, rep] : state.reputations()) {
    emittedFactions.insert(id);
    std::string name = id;
    if(const auto* def = reg.findFaction(id))
      name = def->name;
    j.object()
       .str("id", id)
       .str("name", name)
       .integer("reputation", rep)
     .end();
    }
  for(const auto& [id, def] : reg.factions()) {
    if(def.ownerMod == "gothic" || emittedFactions.find(id) != emittedFactions.end())
      continue;
    j.object()
       .str("id", def.id)
       .str("name", def.name)
       .integer("reputation", state.reputation(def.id))
     .end();
    }
  j.endArray();

  j.array("facts");
  for(const auto& f : state.facts()) {
    j.object()
       .str("fact_id", f.factId)
       .str("mod", f.mod)
       .str("scope", f.scope)
       .str("subject", f.subject)
       .str("text", f.text)
       .integer("t", int64_t(f.gameTimeMs))
       .array("tags");
    for(const auto& tag : f.tags)
      j.item(tag);
    j.endArray().end();
    }
  j.endArray();

  return j.finish();
  }

std::string buildFactJson(const modkit::ModFact& fact) {
  JsonWriter j("mod_fact");
  j.str("fact_id", fact.factId)
   .str("mod", fact.mod)
   .str("scope", fact.scope)
   .str("subject", fact.subject)
   .str("text", fact.text)
   .integer("t", int64_t(fact.gameTimeMs))
   .array("tags");
  for(const auto& tag : fact.tags)
    j.item(tag);
  j.endArray();
  return j.finish();
  }

} // namespace ModBridge
