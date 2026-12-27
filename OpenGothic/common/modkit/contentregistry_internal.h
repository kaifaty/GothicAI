#pragma once

#include "contentregistry.h"
#include "modkit_text.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modkit::detail {

struct LowerKeyScratch final {
  static constexpr size_t StackCapacity = 192;
  char        stack[StackCapacity];
  std::string heap;

  std::string_view format(std::string_view part) {
    const size_t needed = part.size();
    char* dst = needed <= StackCapacity ? stack : (heap.resize(needed), heap.data());
    for(size_t i = 0; i < needed; ++i)
      dst[i] = GothicText::asciiLower(part[i]);
    return std::string_view(dst, needed);
    }

  std::string_view formatPrefixed(std::string_view prefix, std::string_view suffix) {
    const size_t needed = prefix.size() + 1u + suffix.size();
    char* dst = needed <= StackCapacity ? stack : (heap.resize(needed), heap.data());
    for(size_t i = 0; i < prefix.size(); ++i)
      dst[i] = GothicText::asciiLower(prefix[i]);
    dst[prefix.size()] = ':';
    char* sDst = dst + prefix.size() + 1u;
    for(size_t i = 0; i < suffix.size(); ++i)
      sDst[i] = GothicText::asciiLower(suffix[i]);
    return std::string_view(dst, needed);
    }

  std::string_view formatTwoPartPrefixed(std::string_view prefixWithColonLower,
                                         std::string_view midLower,
                                         std::string_view suffix) {
    const size_t needed = prefixWithColonLower.size() + midLower.size() + suffix.size();
    char* dst = needed <= StackCapacity ? stack : (heap.resize(needed), heap.data());
    if(!prefixWithColonLower.empty())
      std::memcpy(dst, prefixWithColonLower.data(), prefixWithColonLower.size());
    if(!midLower.empty())
      std::memcpy(dst + prefixWithColonLower.size(), midLower.data(), midLower.size());
    char* sDst = dst + prefixWithColonLower.size() + midLower.size();
    for(size_t i = 0; i < suffix.size(); ++i)
      sDst[i] = GothicText::asciiLower(suffix[i]);
    return std::string_view(dst, needed);
    }
  };

bool readProtectedAnimals(const rapidjson::Value& animals, CrimeRulesDef::ProtectedAnimals& dst, std::string& error);

struct PathSeg final {
  std::string           key;
  std::optional<size_t> index;
  };

template <class MapT>
auto findWithAlias(const MapT& map, std::string_view id) -> typename MapT::const_iterator {
  if(auto it = map.find(id); it != map.end())
    return it;
  const std::string alias = ContentRegistry::canonicalAliasId(id);
  if(!alias.empty() && alias != id) {
    if(auto it = map.find(alias); it != map.end())
      return it;
    }
  return map.end();
  }

template <class MapT>
auto findMutableWithAlias(MapT& map, std::string_view id) -> typename MapT::iterator {
  if(auto it = map.find(id); it != map.end())
    return it;
  const std::string alias = ContentRegistry::canonicalAliasId(id);
  if(!alias.empty() && alias != id) {
    if(auto it = map.find(alias); it != map.end())
      return it;
    }
  return map.end();
  }

template <class MapT>
bool hasWithAlias(const MapT& map, std::string_view id) {
  return findWithAlias(map, id) != map.end();
  }

// What a reload compares about a world: it cannot move under a running session.
inline std::string worldPlace(const WorldDef& w) { return w.worldFile + "\n" + w.contentDir; }

bool parsePatchPath(std::string_view raw, std::vector<PathSeg>& out, std::string& error);

std::string strOf(const rapidjson::Value& obj, const char* key, std::string_view fallback = {});
std::string strOfAny(const rapidjson::Value& obj, const char* key1, const char* key2,
                     std::string_view fallback = {});

bool expectInt32(const rapidjson::Value& val, int32_t& out, std::string_view field, std::string& error);
bool expectUint32(const rapidjson::Value& val, uint32_t& out, std::string_view field, std::string& error);
bool expectFloat(const rapidjson::Value& val, float& out, std::string_view field, std::string& error);
bool expectBool(const rapidjson::Value& val, bool& out, std::string_view field, std::string& error);
bool expectString(const rapidjson::Value& val, std::string& out, std::string_view field, std::string& error);

bool readVec3(const rapidjson::Value& val, Vec3f& out);
bool readVec3(const rapidjson::Value& val, Vec3f& out, std::string_view field, std::string& error);

bool parseStringVector(const rapidjson::Value& val, std::vector<std::string>& out,
                       std::string_view field, std::string& error);
bool patchStringVector(std::vector<std::string>& vec, const std::vector<PathSeg>& segs, size_t idx,
                       std::string_view op, const rapidjson::Value& val,
                       std::string_view fullPath, std::string& error,
                       bool matchAliases = false);

template <class ElemT, class ParseFn, class KeyFn, class SubPathFn>
bool patchStructVector(std::vector<ElemT>& vec, const std::vector<PathSeg>& segs, size_t idx,
                       std::string_view op, const rapidjson::Value& val,
                       std::string_view fullPath, std::string& error,
                       ParseFn&& parseElem, KeyFn&& getKey, SubPathFn&& patchSubPath,
                       std::initializer_list<const char*> removeObjectKeys) {
  if(idx == segs.size()) {
    if(op == "array_add") {
      ElemT elem{};
      if(!parseElem(val, elem, fullPath, error))
        return false;
      vec.push_back(std::move(elem));
      return true;
      }
    if(op == "array_remove") {
      if(val.IsUint()) {
        const size_t i = val.GetUint();
        if(i >= vec.size()) {
          error = "Index out of bounds in array_remove for '" + std::string(fullPath) + "'";
          return false;
          }
        vec.erase(vec.begin() + ptrdiff_t(i));
        return true;
        }
      std::string matchKey;
      if(val.IsString()) {
        matchKey.assign(val.GetString(), val.GetStringLength());
        } else if(val.IsObject()) {
        for(const char* k : removeObjectKeys) {
          matchKey = strOf(val, k);
          if(!matchKey.empty())
            break;
          }
        }
      if(matchKey.empty()) {
        error = "array_remove on '" + std::string(fullPath) + "' requires string key, object key, or index";
        return false;
        }
      vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const ElemT& el) {
        const std::string k = getKey(el);
        return k == matchKey || ContentRegistry::canonicalAliasId(k) == matchKey;
        }), vec.end());
      return true;
      }
    if(!val.IsArray()) {
      error = "Patch field '" + std::string(fullPath) + "' must be an array";
      return false;
      }
    std::vector<ElemT> next;
    next.reserve(val.Size());
    for(const auto& el : val.GetArray()) {
      ElemT parsed{};
      if(!parseElem(el, parsed, fullPath, error))
        return false;
      next.push_back(std::move(parsed));
      }
    vec = std::move(next);
    return true;
    }

  if(!segs[idx].index.has_value()) {
    error = "Expected array index in path '" + std::string(fullPath) + "'";
    return false;
    }
  const size_t i = *segs[idx].index;
  if(i >= vec.size()) {
    error = "Array index " + std::to_string(i) + " out of bounds in '" + std::string(fullPath) + "'";
    return false;
    }
  if(idx + 1 == segs.size()) {
    if(op == "merge" && val.IsObject()) {
      ElemT merged = vec[i];
      for(auto m = val.MemberBegin(); m != val.MemberEnd(); ++m) {
        const std::string mk(m->name.GetString(), m->name.GetStringLength());
        const std::vector<PathSeg> subSeg{PathSeg{mk, std::nullopt}};
        if(!patchSubPath(merged, subSeg, 0, op, m->value, std::string(fullPath) + "." + mk, error))
          return false;
        }
      vec[i] = std::move(merged);
      return true;
      }
    ElemT parsed{};
    if(!parseElem(val, parsed, fullPath, error))
      return false;
    vec[i] = std::move(parsed);
    return true;
    }
  return patchSubPath(vec[i], segs, idx + 1, op, val, fullPath, error);
  }

int32_t          categoryMainFlag(std::string_view cat) noexcept;
ItemFlag         categoryItemFlags(std::string_view cat) noexcept;
bool             parseAttrCode(const rapidjson::Value& v, int32_t& out);
bool             parseDamageIndex(std::string_view raw, uint32_t& outIdx);
std::string_view damageBitName(uint32_t bitIdx) noexcept;
void             syncSpellDamageTypeFromMask(SpellDef& sp, uint32_t mask, bool explicitZero);

bool     parseItemFlagMask(const rapidjson::Value& val, uint32_t& out,
                           std::string_view fieldPath, std::string& error);
uint32_t parseItemFlagMask(const rapidjson::Value& val, bool& ok);

bool parseUseEffectObj(const rapidjson::Value& obj, ItemUseEffectDef& out,
                       bool strictTypes, std::string_view errorCtx, std::string& error);
bool parseEquipEffectObj(const rapidjson::Value& obj, ItemEquipEffectDef& out,
                         bool strictTypes, std::string_view errorCtx, std::string& error);
bool parseArmorSetObj(const rapidjson::Value& obj, ItemSetDef& out,
                      bool strictTypes, std::string_view errorCtx, std::string& error);
bool parseDocCallObj(const rapidjson::Value& obj, ItemDocumentCallDef& call,
                     bool strictTypes, std::string_view errorCtx, std::string& error);
bool parseDocumentObj(const rapidjson::Value& obj, ItemDocumentDef& out,
                      bool strictTypes, std::string_view errorCtx, std::string& error);
bool parseMapPresetObj(const rapidjson::Value& obj, ItemMapPresetDef& out,
                       bool strictTypes, std::string_view errorCtx, std::string& error);

bool parseTradeCondition(const rapidjson::Value& val, TradeCondition& out,
                         std::string_view key, std::string& error);
bool parseTradeConditions(const rapidjson::Value& obj, TradeBatchDef& batch, std::string& error);
bool parseTradeGrantObj(const rapidjson::Value& obj, TradeGrantDef& grant,
                        bool strictSymbol, std::string_view field, std::string& error);
bool parseTradeGrantArray(const rapidjson::Value& val, std::vector<TradeGrantDef>& out,
                          bool strictSymbol, std::string_view field, std::string& error);

} // namespace modkit::detail
