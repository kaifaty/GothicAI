#include "contentregistry.h"

#include <rapidjson/document.h>

namespace modkit {

namespace {

template <class MapT>
auto findMutableWithAlias(MapT& map, std::string_view id) -> typename MapT::iterator {
  if(auto it = map.find(id); it != map.end())
    return it;
  const std::string alias = ContentRegistry::canonicalAliasId(id);
  if(alias != id) {
    if(auto it = map.find(alias); it != map.end())
      return it;
    }
  return map.end();
  }

} // namespace

bool ContentRegistry::applyPatchesJson(const std::string& modId, std::string_view jsonText,
                                       std::vector<std::string>& warnings, std::string& error) {
  if(frozen) {
    error = "ContentRegistry is frozen; cannot apply patches";
    return false;
    }

  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    error = "Invalid JSON in mod patch file";
    return false;
    }

  auto patchesIt = doc.FindMember("patches");
  if(patchesIt == doc.MemberEnd())
    return true;
  if(!patchesIt->value.IsArray()) {
    error = "Field 'patches' must be an array";
    return false;
    }

  auto recordField = [&](std::string_view domain, const std::string& targetId,
                         const std::string& field, std::string_view op) {
    const auto key = std::make_pair(targetId, field);
    std::string prevMod;
    if(auto prev = patchProvenance.find(key); prev != patchProvenance.end() && prev->second != modId) {
      prevMod = prev->second;
      warnings.push_back("Patch conflict on " + targetId + "." + field + ": '" + modId +
                         "' overwrites '" + prev->second + "'");
      }
    patchProvenance[key] = modId;
    PatchProvenanceRecord rec;
    rec.domain        = std::string(domain);
    rec.targetId      = targetId;
    rec.field         = field;
    rec.op            = std::string(op);
    rec.modId         = modId;
    rec.previousModId = std::move(prevMod);
    rec.order         = static_cast<uint64_t>(patchHistoryLog.size());
    patchHistoryLog.push_back(std::move(rec));
    };

  for(const auto& pVal : patchesIt->value.GetArray()) {
    if(!pVal.IsObject()) {
      error = "Patch entry must be an object";
      return false;
      }
    auto tIt = pVal.FindMember("target");
    if(tIt == pVal.MemberEnd() || !tIt->value.IsString()) {
      error = "Patch entry requires string 'target'";
      return false;
      }
    const std::string target(tIt->value.GetString(), tIt->value.GetStringLength());
    const std::string op = [&]() -> std::string {
      if(auto o = pVal.FindMember("op"); o != pVal.MemberEnd() && o->value.IsString())
        return std::string(o->value.GetString(), o->value.GetStringLength());
      return "merge";
      }();

    if(auto itemIt = findMutableWithAlias(itemsById, target); itemIt != itemsById.end()) {
      if(op != "merge") {
        error = "Unsupported op '" + op + "' for item patch target '" + target + "'";
        return false;
        }
      auto setIt = pVal.FindMember("set");
      if(setIt == pVal.MemberEnd() || !setIt->value.IsObject()) {
        error = "Item patch for '" + target + "' requires object 'set'";
        return false;
        }
      for(auto m = setIt->value.MemberBegin(); m != setIt->value.MemberEnd(); ++m) {
        const std::string field(m->name.GetString(), m->name.GetStringLength());
        if(field == "base_value") {
          if(!m->value.IsInt()) { error = "Patch base_value must be int"; return false; }
          itemIt->second.record.value = m->value.GetInt();
          } else if(field == "name") {
          if(!m->value.IsString()) { error = "Patch name must be string"; return false; }
          itemIt->second.record.name.assign(m->value.GetString(), m->value.GetStringLength());
          } else if(field == "description") {
          if(!m->value.IsString()) { error = "Patch description must be string"; return false; }
          itemIt->second.record.description.assign(m->value.GetString(), m->value.GetStringLength());
          } else if(field == "stackable") {
          if(!m->value.IsBool()) { error = "Patch stackable must be bool"; return false; }
          itemIt->second.stackable = m->value.GetBool();
          } else if(field == "disabled") {
          if(!m->value.IsBool()) { error = "Patch disabled must be bool"; return false; }
          itemIt->second.disabled = m->value.GetBool();
          } else {
          error = "Unsupported item patch field '" + field + "'";
          return false;
          }
        recordField("items", itemIt->first, field, op);
        }
      continue;
      }

    if(auto recIt = findMutableWithAlias(recipesById, target); recIt != recipesById.end()) {
      if(op == "add_ingredient") {
        const rapidjson::Value* src = &pVal;
        if(auto vIt = pVal.FindMember("value"); vIt != pVal.MemberEnd() && vIt->value.IsObject())
          src = &vIt->value;
        auto idIt = src->FindMember("item");
        if(idIt == src->MemberEnd() || !idIt->value.IsString()) {
          error = "Recipe add_ingredient requires 'item'";
          return false;
          }
        RecipeIngredient ing;
        ing.itemId.assign(idIt->value.GetString(), idIt->value.GetStringLength());
        if(auto c = src->FindMember("count"); c != src->MemberEnd() && c->value.IsUint())
          ing.count = std::max(1u, c->value.GetUint());
        recIt->second.ingredients.push_back(std::move(ing));
        recordField("recipes", recIt->first, "ingredients", op);
        } else if(op == "remove_ingredient") {
        std::string remId;
        if(auto it = pVal.FindMember("item"); it != pVal.MemberEnd() && it->value.IsString())
          remId.assign(it->value.GetString(), it->value.GetStringLength());
        else if(auto vIt = pVal.FindMember("value"); vIt != pVal.MemberEnd() && vIt->value.IsString())
          remId.assign(vIt->value.GetString(), vIt->value.GetStringLength());
        else {
          error = "Recipe remove_ingredient requires string 'item' or 'value'";
          return false;
          }
        auto& ings = recIt->second.ingredients;
        for(auto it = ings.begin(); it != ings.end();) {
          if(it->itemId == remId)
            it = ings.erase(it);
          else
            ++it;
          }
        recordField("recipes", recIt->first, "ingredients", op);
        } else if(op == "merge") {
        auto setIt = pVal.FindMember("set");
        if(setIt == pVal.MemberEnd() || !setIt->value.IsObject()) {
          error = "Recipe patch for '" + target + "' requires object 'set'";
          return false;
          }
        for(auto m = setIt->value.MemberBegin(); m != setIt->value.MemberEnd(); ++m) {
          const std::string field(m->name.GetString(), m->name.GetStringLength());
          if(field == "disabled") {
            if(!m->value.IsBool()) { error = "Patch disabled must be bool"; return false; }
            recIt->second.disabled = m->value.GetBool();
            } else {
            error = "Unsupported recipe patch field '" + field + "'";
            return false;
            }
          recordField("recipes", recIt->first, field, op);
          }
        } else {
        error = "Unsupported op '" + op + "' for recipe patch target '" + target + "'";
        return false;
        }
      continue;
      }

    error = "Patch target '" + target + "' not found in registry";
    return false;
    }

  return true;
  }

} // namespace modkit
