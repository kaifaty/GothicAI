#pragma once

#include <string>

class JsonWriter;
class World;
namespace modkit {
struct ModFact;
}

// Modkit Phase 3/R3 projection from engine ModHost/ContentRegistry into the AI protocol (v66/v68).
namespace ModBridge {

// Appends v68 WorldPack handshake fields (`game_id`, `ai_pack`, `ai_overlays`) onto `hello`.
void appendHelloWorldPack(JsonWriter& writer, const World* world);

// Builds a `mod_catalog` JSON message describing active mods, mod items, recipes, quests,
// faction reputations and recorded facts. Returns empty string if no mods are loaded.
std::string buildCatalogJson(const World& world);

// Builds a `mod_fact` JSON message for a newly recorded mod fact.
std::string buildFactJson(const modkit::ModFact& fact);

} // namespace ModBridge
