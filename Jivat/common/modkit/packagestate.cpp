#include "packagestate.h"

#include "savearchive.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <charconv>
#include <stdexcept>
#include <utility>

namespace modkit {

namespace {

bool validScope(std::string_view scope) {
  if(scope == "world")
    return true;
  const auto colon = scope.find(':');
  if(colon == std::string_view::npos)
    return false;
  const auto kind = scope.substr(0, colon);
  if(kind != "party" && kind != "player" && kind != "object")
    return false;
  const auto id = scope.substr(colon + 1);
  if(id.empty() || id.front() == '0')
    return false;
  uint64_t value = 0;
  const auto end = id.data() + id.size();
  const auto result = std::from_chars(id.data(), end, value);
  return result.ec == std::errc{} && result.ptr == end;
  }

void writePropValue(rapidjson::Writer<rapidjson::StringBuffer>& w, const ItemPropValue& v) {
  switch(v.index()) {
    case 0:
      w.Int64(std::get<int64_t>(v));
      break;
    case 1:
      w.Double(std::get<double>(v));
      break;
    case 2:
      w.Bool(std::get<bool>(v));
      break;
    case 3: {
      const auto& s = std::get<std::string>(v);
      w.String(s.data(), rapidjson::SizeType(s.size()));
      break;
      }
    }
  }

void writeValues(rapidjson::Writer<rapidjson::StringBuffer>& w, const PackageState::ModBucket::Values& values) {
  w.StartObject();
  for(const auto& [key, value] : values) {
    w.Key(key.data(), rapidjson::SizeType(key.size()));
    writePropValue(w, value);
    }
  w.EndObject();
  }

bool readPropValue(const rapidjson::Value& v, ItemPropValue& out) {
  if(v.IsBool()) {
    out = v.GetBool();
    return true;
    }
  if(v.IsInt64()) {
    out = v.GetInt64();
    return true;
    }
  if(v.IsUint64()) {
    out = int64_t(v.GetUint64());
    return true;
    }
  if(v.IsNumber()) {
    out = v.GetDouble();
    return true;
    }
  if(v.IsString()) {
    out = std::string(v.GetString(), v.GetStringLength());
    return true;
    }
  return false;
  }

} // namespace

std::optional<ItemPropValue> PackageState::get(std::string_view modId, std::string_view key) const {
  auto mit = stateByMod.find(modId);
  if(mit == stateByMod.end())
    return std::nullopt;
  auto kit = mit->second.values.find(key);
  if(kit == mit->second.values.end())
    return std::nullopt;
  return kit->second;
  }

void PackageState::set(const std::string& modId, const std::string& key, ItemPropValue value) {
  stateByMod[modId].values[key] = std::move(value);
  }

std::optional<ItemPropValue> PackageState::getScoped(std::string_view modId, std::string_view scope, std::string_view key) const {
  const auto* b = bucket(modId);
  if(!b)
    return std::nullopt;
  const auto group = b->scoped.find(scope);
  if(group == b->scoped.end())
    return std::nullopt;
  const auto entry = group->second.find(key);
  if(entry == group->second.end())
    return std::nullopt;
  return entry->second;
  }

void PackageState::setScoped(const std::string& modId, const std::string& scope, const std::string& key, ItemPropValue value) {
  if(!validScope(scope))
    throw std::invalid_argument("Invalid package state scope");
  stateByMod[modId].scoped[scope][key] = std::move(value);
  }

void PackageState::erase(const std::string& modId, std::string_view key) {
  auto mit = stateByMod.find(modId);
  if(mit != stateByMod.end()) {
    if(auto kit = mit->second.values.find(key); kit != mit->second.values.end())
      mit->second.values.erase(kit);
    }
  }

uint32_t PackageState::schemaOf(std::string_view modId) const {
  auto mit = stateByMod.find(modId);
  return mit == stateByMod.end() ? 0u : mit->second.schema;
  }

void PackageState::setSchema(const std::string& modId, uint32_t schema) {
  stateByMod[modId].schema = schema;
  }

const PackageState::ModBucket* PackageState::bucket(std::string_view modId) const {
  auto mit = stateByMod.find(modId);
  return mit == stateByMod.end() ? nullptr : &mit->second;
  }

PackageState::ModBucket& PackageState::mutableBucket(const std::string& modId) {
  return stateByMod[modId];
  }

bool PackageState::hasOnceKey(std::string_view modId, std::string_view key) const {
  auto mit = onceByMod.find(std::string(modId));
  if(mit == onceByMod.end())
    return false;
  return mit->second.find(std::string(key)) != mit->second.end();
  }

void PackageState::markOnceKey(const std::string& modId, const std::string& key) {
  onceByMod[modId].insert(key);
  }

void PackageState::clear() {
  stateByMod.clear();
  onceByMod.clear();
  }

std::string PackageState::serializeModJson(std::string_view modId) const {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  const ModBucket empty;
  const auto* b = bucket(modId);
  if(!b)
    b = &empty;
  w.Key("state_schema");
  w.Uint(b->schema);
  w.Key("values");
  writeValues(w, b->values);
  if(!b->scoped.empty()) {
    w.Key("scopes");
    w.StartObject();
    for(const auto& [scope, values] : b->scoped) {
      w.Key(scope.data(), rapidjson::SizeType(scope.size()));
      writeValues(w, values);
      }
    w.EndObject();
    }
  w.EndObject();
  return std::string(sb.GetString(), sb.GetSize());
  }

bool PackageState::deserializeModJson(const std::string& modId, std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid mod state JSON for '" + modId + "'";
    return false;
    }
  ModBucket b;
  if(auto it = doc.FindMember("state_schema"); it != doc.MemberEnd() && it->value.IsUint())
    b.schema = it->value.GetUint();
  if(auto vit = doc.FindMember("values"); vit != doc.MemberEnd() && vit->value.IsObject()) {
    for(auto m = vit->value.MemberBegin(); m != vit->value.MemberEnd(); ++m) {
      ItemPropValue pv;
      if(!readPropValue(m->value, pv)) {
        error = "Non-scalar value in mod state '" + modId + "'";
        return false;
        }
      b.values.emplace(std::string(m->name.GetString(), m->name.GetStringLength()), std::move(pv));
      }
    }
  bool seenScopes = false;
  for(const auto& field : doc.GetObject()) {
    if(std::string_view(field.name.GetString(), field.name.GetStringLength()) != "scopes")
      continue;
    if(seenScopes || !field.value.IsObject()) {
      error = "Expected one state scopes object for '" + modId + "'";
      return false;
      }
    seenScopes = true;
    for(const auto& group : field.value.GetObject()) {
      const std::string scope(group.name.GetString(), group.name.GetStringLength());
      if(!validScope(scope) || !group.value.IsObject() || b.scoped.contains(scope)) {
        error = "Invalid or duplicate state scope for '" + modId + "'";
        return false;
        }
      auto& values = b.scoped[scope];
      for(const auto& entry : group.value.GetObject()) {
        ItemPropValue value;
        if((entry.value.IsUint64() && !entry.value.IsInt64()) || !readPropValue(entry.value, value) ||
           !values.emplace(std::string(entry.name.GetString(), entry.name.GetStringLength()), std::move(value)).second) {
          error = "Invalid or duplicate scoped value for '" + modId + "'";
          return false;
          }
        }
      }
    }
  stateByMod[modId] = std::move(b);
  return true;
  }

std::string PackageState::serializeOnceJson() const {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  for(const auto& [modId, keys] : onceByMod) {
    w.Key(modId.data(), rapidjson::SizeType(modId.size()));
    w.StartArray();
    for(const auto& k : keys)
      w.String(k.data(), rapidjson::SizeType(k.size()));
    w.EndArray();
    }
  w.EndObject();
  return std::string(sb.GetString(), sb.GetSize());
  }

bool PackageState::deserializeOnceJson(std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid mods/once.json";
    return false;
    }
  onceByMod.clear();
  for(auto m = doc.MemberBegin(); m != doc.MemberEnd(); ++m) {
    if(!m->value.IsArray())
      continue;
    std::string modId(m->name.GetString(), m->name.GetStringLength());
    auto& dst = onceByMod[modId];
    for(const auto& el : m->value.GetArray()) {
      if(el.IsString())
        dst.emplace(el.GetString(), el.GetStringLength());
      }
    }
  return true;
  }

void PackageState::save(SaveArchive& fout) const {
  saveOnce(fout);
  saveBuckets(fout);
  }

void PackageState::saveOnce(SaveArchive& fout) const {
  fout.setEntry("mods/once.json");
  fout.write(serializeOnceJson());
  }

void PackageState::saveBuckets(SaveArchive& fout) const {
  for(const auto& [modId, b] : stateByMod) {
    (void)b;
    const std::string stateJson = serializeModJson(modId);
    fout.setEntry("mods/state/", modId, ".json");
    fout.write(stateJson);
    }
  }

bool PackageState::load(SaveArchive& fin, const std::vector<std::string>& modIds, std::string& error) {
  clear();
  if(!loadOnce(fin, error))
    return false;
  for(const auto& modId : modIds)
    if(!loadBucket(fin, modId, error))
      return false;
  return true;
  }

bool PackageState::loadOnce(SaveArchive& fin, std::string& error) {
  if(!fin.setEntry("mods/once.json"))
    return true;
  std::string onceJson;
  fin.read(onceJson);
  return deserializeOnceJson(onceJson, error);
  }

bool PackageState::loadBucket(SaveArchive& fin, const std::string& modId, std::string& error) {
  if(!fin.setEntry("mods/state/", modId, ".json"))
    return true;
  std::string stateJson;
  fin.read(stateJson);
  return deserializeModJson(modId, stateJson, error);
  }

} // namespace modkit
