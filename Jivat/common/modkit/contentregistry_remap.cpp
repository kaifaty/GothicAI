#include "contentregistry.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace modkit {

std::string ContentRegistry::serializeManifestJson(const std::vector<ModManifest>& activeMods,
                                                   std::string_view gameId) const {
  rapidjson::StringBuffer buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);

  w.StartObject();
  w.Key("format");
  w.Int(ManifestFormat);
  if(!gameId.empty()) {
    w.Key("game_id");
    w.String(gameId.data(), rapidjson::SizeType(gameId.size()));
    }

  w.Key("mods");
  w.StartArray();
  for(const auto& m : activeMods) {
    w.StartObject();
    w.Key("id");
    w.String(m.id.data(), rapidjson::SizeType(m.id.size()));
    w.Key("version");
    w.String(m.version.data(), rapidjson::SizeType(m.version.size()));
    w.Key("state_schema");
    w.Uint(m.stateSchema);
    w.EndObject();
    }
  w.EndArray();

  w.Key("registry_map");
  w.StartObject();
  for(const auto& [canonicalId, item] : itemsById) {
    const std::string emittedId = (canonicalId.compare(0, 7, "gothic:") == 0)
                                    ? canonicalAliasId(canonicalId)
                                    : canonicalId;
    w.Key(emittedId.data(), rapidjson::SizeType(emittedId.size()));
    w.Uint(item.runtimeId);
    }
  w.EndObject();

  if(!npcsById.empty()) {
    w.Key("npc_registry_map");
    w.StartObject();
    for(const auto& [canonicalId, npc] : npcsById) {
      const std::string emittedId = (canonicalId.compare(0, 7, "gothic:") == 0)
                                      ? canonicalAliasId(canonicalId)
                                      : canonicalId;
      w.Key(emittedId.data(), rapidjson::SizeType(emittedId.size()));
      w.Uint(npc.runtimeId);
      }
    w.EndObject();
    }
  w.EndObject();

  return std::string(buf.GetString(), buf.GetSize());
  }

bool ContentRegistry::manifestHasNpcRegistryMap(std::string_view savedManifestJson) {
  if(savedManifestJson.empty())
    return false;
  rapidjson::Document doc;
  doc.Parse(savedManifestJson.data(), savedManifestJson.size());
  if(doc.HasParseError() || !doc.IsObject())
    return false;
  return doc.HasMember("npc_registry_map");
  }

bool ContentRegistry::buildSaveRemap(std::string_view savedManifestJson,
                                     std::unordered_map<uint32_t, uint32_t>& oldToNew,
                                     std::vector<std::string>& missingArchetypes,
                                     std::string& error) const {
  std::unordered_map<uint32_t, uint32_t> unusedNpcRemap;
  return buildSaveRemap(savedManifestJson, oldToNew, unusedNpcRemap, missingArchetypes, error);
  }

bool ContentRegistry::buildSaveRemap(std::string_view savedManifestJson,
                                     std::unordered_map<uint32_t, uint32_t>& oldToNewItems,
                                     std::unordered_map<uint32_t, uint32_t>& oldToNewNpcs,
                                     std::vector<std::string>& missingArchetypes,
                                     std::string& error) const {
  oldToNewItems.clear();
  oldToNewNpcs.clear();
  missingArchetypes.clear();

  rapidjson::Document doc;
  doc.Parse(savedManifestJson.data(), savedManifestJson.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid saved mods/manifest.json";
    return false;
    }

  auto fmtIt = doc.FindMember("format");
  if(fmtIt == doc.MemberEnd() || !fmtIt->value.IsInt() || fmtIt->value.GetInt() != ManifestFormat) {
    error = "Unsupported mods/manifest.json format version";
    return false;
    }

  auto mapIt = doc.FindMember("registry_map");
  if(mapIt == doc.MemberEnd() || !mapIt->value.IsObject()) {
    error = "Missing 'registry_map' in mods/manifest.json";
    return false;
    }

  for(auto m = mapIt->value.MemberBegin(); m != mapIt->value.MemberEnd(); ++m) {
    if(!m->value.IsUint()) {
      error = "Invalid runtimeId in mods/manifest.json registry_map";
      return false;
      }
    const std::string canonicalId(m->name.GetString(), m->name.GetStringLength());
    const uint32_t oldId = m->value.GetUint();
    if(const auto* item = findItem(canonicalId))
      oldToNewItems[oldId] = item->runtimeId;
    else
      missingArchetypes.push_back(canonicalId);
    }

  if(auto npcIt = doc.FindMember("npc_registry_map"); npcIt != doc.MemberEnd()) {
    if(!npcIt->value.IsObject()) {
      error = "Invalid 'npc_registry_map' in mods/manifest.json";
      return false;
      }
    for(auto m = npcIt->value.MemberBegin(); m != npcIt->value.MemberEnd(); ++m) {
      if(!m->value.IsUint()) {
        error = "Invalid runtimeId in mods/manifest.json npc_registry_map";
        return false;
        }
      const std::string canonicalId(m->name.GetString(), m->name.GetStringLength());
      const uint32_t oldId = m->value.GetUint();
      if(const auto* npc = findNpc(canonicalId))
        oldToNewNpcs[oldId] = npc->runtimeId;
      else
        missingArchetypes.push_back(canonicalId);
      }
    }

  return true;
  }

} // namespace modkit
