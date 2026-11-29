#include "modstate.h"

#include "savearchive.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <vector>

namespace modkit {

namespace {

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

std::optional<ItemPropValue> ModStateStore::get(std::string_view modId, std::string_view key) const {
  auto mit = stateByMod.find(std::string(modId));
  if(mit == stateByMod.end())
    return std::nullopt;
  auto kit = mit->second.values.find(std::string(key));
  if(kit == mit->second.values.end())
    return std::nullopt;
  return kit->second;
  }

void ModStateStore::set(const std::string& modId, const std::string& key, ItemPropValue value) {
  stateByMod[modId].values[key] = std::move(value);
  }

void ModStateStore::erase(const std::string& modId, std::string_view key) {
  auto mit = stateByMod.find(modId);
  if(mit != stateByMod.end())
    mit->second.values.erase(std::string(key));
  }

uint32_t ModStateStore::schemaOf(std::string_view modId) const {
  auto mit = stateByMod.find(std::string(modId));
  return mit == stateByMod.end() ? 0u : mit->second.schema;
  }

void ModStateStore::setSchema(const std::string& modId, uint32_t schema) {
  stateByMod[modId].schema = schema;
  }

const ModStateStore::ModBucket* ModStateStore::bucket(std::string_view modId) const {
  auto mit = stateByMod.find(std::string(modId));
  return mit == stateByMod.end() ? nullptr : &mit->second;
  }

ModStateStore::ModBucket& ModStateStore::mutableBucket(const std::string& modId) {
  return stateByMod[modId];
  }

bool ModStateStore::hasOnceKey(std::string_view modId, std::string_view key) const {
  auto mit = onceByMod.find(std::string(modId));
  if(mit == onceByMod.end())
    return false;
  return mit->second.find(std::string(key)) != mit->second.end();
  }

void ModStateStore::markOnceKey(const std::string& modId, const std::string& key) {
  onceByMod[modId].insert(key);
  }

void ModStateStore::clear() {
  stateByMod.clear();
  onceByMod.clear();
  }

std::string ModStateStore::serializeModJson(std::string_view modId) const {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  const auto* b = bucket(modId);
  w.Key("state_schema");
  w.Uint(b ? b->schema : 1u);
  w.Key("values");
  w.StartObject();
  if(b) {
    for(const auto& [k, v] : b->values) {
      w.Key(k.data(), rapidjson::SizeType(k.size()));
      writePropValue(w, v);
      }
    }
  w.EndObject();
  w.EndObject();
  return std::string(sb.GetString(), sb.GetSize());
  }

bool ModStateStore::deserializeModJson(const std::string& modId, std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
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
  stateByMod[modId] = std::move(b);
  return true;
  }

std::string ModStateStore::serializeOnceJson() const {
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

bool ModStateStore::deserializeOnceJson(std::string_view jsonText, std::string& error) {
  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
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

void ModStateStore::save(SaveArchive& fout) const {
  {
    const std::string onceJson = serializeOnceJson();
    fout.setEntry("mods/once.json");
    fout.write(onceJson);
  }
  for(const auto& [modId, b] : stateByMod) {
    (void)b;
    const std::string stateJson = serializeModJson(modId);
    fout.setEntry("mods/state/", modId, ".json");
    fout.write(stateJson);
    }
  }

bool ModStateStore::load(SaveArchive& fin, const std::vector<std::string>& modIds, std::string& error) {
  clear();
  if(fin.setEntry("mods/once.json")) {
    std::string onceJson;
    fin.read(onceJson);
    if(!deserializeOnceJson(onceJson, error))
      return false;
    }
  for(const auto& modId : modIds) {
    if(fin.setEntry("mods/state/", modId, ".json")) {
      std::string stateJson;
      fin.read(stateJson);
      if(!deserializeModJson(modId, stateJson, error))
        return false;
      }
    }
  return true;
  }

} // namespace modkit
