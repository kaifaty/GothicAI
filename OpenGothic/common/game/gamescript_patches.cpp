#include "gamescript.h"

#include "gamescript_programs.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/spelldefinitions.h"
#include "game/gamesession.h"
#include "modkit/contentregistry.h"
#include "outputunits.h"
#include "world/objects/item.h"

namespace {

bool parseItemDamageIndex(std::string_view raw, uint32_t& outIdx) noexcept {
  auto eqIgnoreCase = [](std::string_view a, std::string_view b) {
    if(a.size() != b.size())
      return false;
    for(size_t i = 0; i < a.size(); ++i) {
      if(std::tolower(static_cast<unsigned char>(a[i])) != static_cast<unsigned char>(b[i]))
        return false;
      }
    return true;
    };
  if(eqIgnoreCase(raw, "barrier") || raw == "0") { outIdx = DamageType::BARRIER; return true; }
  if(eqIgnoreCase(raw, "blunt")   || raw == "1") { outIdx = DamageType::BLUNT;   return true; }
  if(eqIgnoreCase(raw, "edge")    || raw == "2") { outIdx = DamageType::EDGE;    return true; }
  if(eqIgnoreCase(raw, "fire")    || raw == "3") { outIdx = DamageType::FIRE;    return true; }
  if(eqIgnoreCase(raw, "fly")     || raw == "4") { outIdx = DamageType::FLY;     return true; }
  if(eqIgnoreCase(raw, "magic")   || raw == "5") { outIdx = DamageType::MAGIC;   return true; }
  if(eqIgnoreCase(raw, "point")   || raw == "6") { outIdx = DamageType::POINT;   return true; }
  if(eqIgnoreCase(raw, "fall")    || raw == "7") { outIdx = DamageType::FALL;    return true; }
  return false;
  }

bool parseBracketIndex(std::string_view field, std::string_view prefix, size_t limit, size_t& outIdx) noexcept {
  if(!field.starts_with(prefix))
    return false;
  std::string_view rest = field.substr(prefix.size());
  if(rest.size() < 3 || rest.front() != '[' || rest.back() != ']')
    return false;
  rest = rest.substr(1, rest.size() - 2);
  if(rest.empty())
    return false;
  size_t val = 0;
  for(char c : rest) {
    if(c < '0' || c > '9')
      return false;
    val = val * 10u + size_t(c - '0');
    if(val >= limit)
      return false;
    }
  outIdx = val;
  return true;
  }

bool parseSubKeyOrBracket(std::string_view field, std::string_view prefix, std::string_view& outSub) noexcept {
  if(!field.starts_with(prefix))
    return false;
  std::string_view rest = field.substr(prefix.size());
  if(rest.starts_with(".")) {
    outSub = rest.substr(1);
    return !outSub.empty();
    }
  if(rest.size() >= 3 && rest.front() == '[' && rest.back() == ']') {
    outSub = rest.substr(1, rest.size() - 2);
    return !outSub.empty();
    }
  return false;
  }

void recomputePatchedItemDamage(ItemRecord& rec) noexcept {
  int32_t total = 0;
  int32_t mask  = 0;
  for(uint32_t i = 0; i < DamageType::NUM; ++i) {
    if(rec.damage[i] > 0) {
      total += rec.damage[i];
      mask  |= int32_t(1u << i);
      }
    }
  rec.damage_total = total;
  rec.damage_type  = mask;
  }

void overlayPatchedItemField(ItemRecord& dst, const ItemRecord& src, std::string_view field, std::string_view op) {
  if(field == "base_value" || field == "value") { dst.value = src.value; return; }
  if(field == "name")           { dst.name = src.name; return; }
  if(field == "name_id")        { dst.name_id = src.name_id; return; }
  if(field == "description")    { dst.description = src.description; return; }
  if(field == "visual")         { dst.visual = src.visual; return; }
  if(field == "visual_change")  { dst.visual_change = src.visual_change; return; }
  if(field == "effect")         { dst.effect = src.effect; return; }
  if(field == "scheme_name")    { dst.scheme_name = src.scheme_name; return; }
  if(field == "weight")         { dst.weight = src.weight; return; }
  if(field == "hp")             { dst.hp = src.hp; return; }
  if(field == "hp_max")         { dst.hp_max = src.hp_max; return; }
  if(field == "main_flag")      { dst.main_flag = src.main_flag; return; }
  if(field == "flags")          { dst.flags = src.flags; return; }
  if(field == "category")       { dst.main_flag = src.main_flag; dst.flags = src.flags; return; }
  if(field == "range")          { dst.range = src.range; return; }
  if(field == "wear")           { dst.wear = src.wear; return; }
  if(field == "material")       { dst.material = src.material; return; }
  if(field == "nutrition")      { dst.nutrition = src.nutrition; return; }
  if(field == "munition")       { dst.munition = src.munition; return; }
  if(field == "spell")          { dst.spell = src.spell; return; }
  if(field == "mag_circle")     { dst.mag_circle = src.mag_circle; return; }
  if(field == "owner_guild")    { dst.owner_guild = src.owner_guild; return; }
  if(field == "disguise_guild") { dst.disguise_guild = src.disguise_guild; return; }
  if(field == "visual_skin")    { dst.visual_skin = src.visual_skin; return; }
  if(field == "inv_zbias")      { dst.inv_zbias = src.inv_zbias; return; }
  if(field == "inv_rot_x")      { dst.inv_rot_x = src.inv_rot_x; return; }
  if(field == "inv_rot_y")      { dst.inv_rot_y = src.inv_rot_y; return; }
  if(field == "inv_rot_z")      { dst.inv_rot_z = src.inv_rot_z; return; }
  if(field == "inv_animate")    { dst.inv_animate = src.inv_animate; return; }
  if(field == "damage_total")   { dst.damage_total = src.damage_total; return; }
  if(field == "damage_type")    { dst.damage_type = src.damage_type; return; }

  if(field == "damage") {
    for(uint32_t i = 0; i < DamageType::NUM; ++i) {
      if(op == "set" || src.damage[i] != 0)
        dst.damage[i] = src.damage[i];
      }
    recomputePatchedItemDamage(dst);
    return;
    }

  if(field == "protection") {
    for(uint32_t i = 0; i < DamageType::NUM; ++i) {
      if(op == "set" || src.protection[i] != 0)
        dst.protection[i] = src.protection[i];
      }
    return;
    }

  std::string_view sub;
  if(parseSubKeyOrBracket(field, "damage", sub)) {
    uint32_t dIdx = 0;
    if(parseItemDamageIndex(sub, dIdx)) {
      dst.damage[dIdx] = src.damage[dIdx];
      recomputePatchedItemDamage(dst);
      }
    return;
    }

  if(parseSubKeyOrBracket(field, "protection", sub)) {
    uint32_t dIdx = 0;
    if(parseItemDamageIndex(sub, dIdx))
      dst.protection[dIdx] = src.protection[dIdx];
    return;
    }

  size_t idx = 0;
  if(parseBracketIndex(field, "text", ItemRecord::text_count, idx)) {
    dst.text[idx] = src.text[idx];
    return;
    }
  if(parseBracketIndex(field, "count", ItemRecord::text_count, idx)) {
    dst.count[idx] = src.count[idx];
    return;
    }
  if(parseBracketIndex(field, "cond_atr", ItemRecord::condition_count, idx)) {
    dst.cond_atr[idx] = src.cond_atr[idx];
    return;
    }
  if(parseBracketIndex(field, "cond_value", ItemRecord::condition_count, idx)) {
    dst.cond_value[idx] = src.cond_value[idx];
    return;
    }
  if(parseBracketIndex(field, "change_atr", ItemRecord::condition_count, idx)) {
    dst.change_atr[idx] = src.change_atr[idx];
    return;
    }
  if(parseBracketIndex(field, "change_value", ItemRecord::condition_count, idx)) {
    dst.change_value[idx] = src.change_value[idx];
    return;
    }
  }

} // namespace

std::string_view GameScript::activeLocaleCode() const noexcept {
  const auto* catalog = baseNativeCatalog();
  if(catalog != nullptr && catalog->profile == &NativeBaseCatalog::polish)
    return "pl";
  return "ru";
  }

std::string_view GameScript::resolvePatchedStringText(const modkit::StringEntryDef& entry) const noexcept {
  static constexpr char kEmptyString[] = "";
  if(entry.disabled)
    return std::string_view(kEmptyString, 0);
  const std::string_view locale = activeLocaleCode();
  if(!locale.empty()) {
    if(auto it = entry.text.find(std::string(locale)); it != entry.text.end() && !it->second.empty())
      return it->second;
    }
  if(auto it = entry.text.find("default"); it != entry.text.end() && !it->second.empty())
    return it->second;
  if(auto it = entry.text.find("en"); it != entry.text.end() && !it->second.empty())
    return it->second;
  if(!entry.text.empty())
    return entry.text.begin()->second;
  return std::string_view(kEmptyString, 0);
  }

bool GameScript::hasPatchedOutputUnit(std::string_view key) const {
  if(patchedOuKeys.empty() && removedOuKeys.empty())
    return false;
  std::string upper;
  upper.reserve(key.size());
  for(char c : key)
    upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  return patchedOuKeys.contains(upper) || removedOuKeys.contains(upper);
  }

bool GameScript::hasPatchedTradeFunction(std::string_view upperFn) const {
  if(patchedTradeFns.empty())
    return false;
  std::string upper;
  upper.reserve(upperFn.size());
  for(char c : upperFn)
    upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  return patchedTradeFns.contains(upper);
  }

std::string GameScript::resolveOutputAudioCue(std::string_view outputname) const {
  if(!patchedOuKeys.empty() || !removedOuKeys.empty()) {
    std::string upper;
    upper.reserve(outputname.size());
    for(char c : outputname)
      upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    if(removedOuKeys.contains(upper))
      return {};
    if(const auto it = patchedOuKeys.find(upper); it != patchedOuKeys.end()) {
      if(const auto* entry = owner.contentRegistry().findString(it->second)) {
        if(entry->disabled)
          return {};
        if(!entry->audio.empty()) {
          if(entry->audio.find('.') != std::string::npos)
            return entry->audio;
          return entry->audio + ".WAV";
          }
        }
      }
    }
  return std::string(outputname) + ".WAV";
  }

std::optional<std::string_view> GameScript::patchedUiStringText(std::string_view name) const {
  static constexpr char kEmptyString[] = "";
  if(patchedUiStringKeys.empty() && removedUiStringKeys.empty())
    return std::nullopt;
  std::string upper;
  upper.reserve(name.size());
  for(char c : name)
    upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  if(removedUiStringKeys.contains(upper))
    return std::string_view(kEmptyString, 0);
  if(const auto it = patchedUiStringKeys.find(upper); it != patchedUiStringKeys.end()) {
    if(const auto* entry = owner.contentRegistry().findString(it->second))
      return entry->disabled ? std::string_view(kEmptyString, 0) : resolvePatchedStringText(*entry);
    }
  return std::nullopt;
  }

int32_t GameScript::stockSpellManaCost(int32_t spellId, std::string_view fallbackCostSymbol) const {
  if(const auto it = patchedSpellManaByRuntimeId.find(spellId); it != patchedSpellManaByRuntimeId.end())
    return it->second;
  return itemRuntimeInt(fallbackCostSymbol);
  }

bool GameScript::isNpcDisabledRuntime(uint32_t id) const {
  if(disabledNpcRuntimeIds.contains(id))
    return true;
  if(id >= modkit::ContentRegistry::ModNpcIdBase) {
    const auto* arch = owner.contentRegistry().findNpcByRuntimeId(id);
    return arch == nullptr || arch->disabled;
    }
  if(const auto* arch = owner.contentRegistry().findNpcByRuntimeId(id))
    return arch->disabled;
  return false;
  }

void GameScript::refreshPatchedDialogs(const modkit::ContentRegistry& registry) {
  disabledDialogInfoIds.clear();
  patchedOuKeys.clear();
  removedOuKeys.clear();
  patchedUiStringKeys.clear();
  removedUiStringKeys.clear();
  msgTimings.clear();

  std::unordered_map<std::string, std::unordered_set<std::string>> patchedDialogFields;
  std::unordered_set<std::string> removedDialogIds;
  std::unordered_set<std::string> patchedStringIds;
  std::unordered_set<std::string> removedStringIds;
  for(const auto& rec : registry.patchHistory()) {
    if(rec.domain == "dialogs") {
      if(rec.op == "remove")
        removedDialogIds.insert(rec.targetId);
      else
        patchedDialogFields[rec.targetId].insert(rec.field);
      } else if(rec.domain == "strings") {
      if(rec.op == "remove")
        removedStringIds.insert(rec.targetId);
      else
        patchedStringIds.insert(rec.targetId);
      }
    }

  const auto* catalog = baseNativeCatalog();
  auto toUpperSuffix = [](std::string_view canonicalId) {
    const size_t colon = canonicalId.find(':');
    const std::string_view suffix = (colon != std::string_view::npos) ? canonicalId.substr(colon + 1) : canonicalId;
    std::string out;
    out.reserve(suffix.size());
    for(char c : suffix)
      out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    return out;
    };

  std::unordered_set<uint32_t> overriddenDescIds;
  if(catalog != nullptr) {
    for(const auto& id : removedDialogIds) {
      if(const auto* ident = NativeBaseCatalog::findIdentity(catalog->identities.dialogs, toUpperSuffix(id)))
        disabledDialogInfoIds.insert(ident->id);
      }
    for(const auto& [id, fields] : patchedDialogFields) {
      const auto* dlg = registry.findDialog(id);
      if(dlg == nullptr)
        continue;
      const auto* ident = NativeBaseCatalog::findIdentity(catalog->identities.dialogs, toUpperSuffix(id));
      if(ident == nullptr)
        continue;
      if(dlg->disabled) {
        disabledDialogInfoIds.insert(ident->id);
        continue;
        }
      if(auto* info = findInfo(ident->id)) {
        const bool allFields = fields.contains("");
        if(allFields || fields.contains("title") || fields.contains("description")) {
          info->description = dlg->title;
          overriddenDescIds.insert(ident->id);
          }
        if(allFields || fields.contains("nr"))
          info->nr = dlg->nr;
        if(allFields || fields.contains("important"))
          info->important = dlg->important ? 1 : 0;
        if(allFields || fields.contains("permanent"))
          info->permanent = dlg->permanent ? 1 : 0;
        if(allFields || fields.contains("trade"))
          info->trade = dlg->trade ? 1 : 0;
        if((allFields || fields.contains("npc")) && !dlg->npc.empty()) {
          if(const auto npcRtId = storyNpcId(dlg->npc))
            info->npc = int32_t(*npcRtId);
          }
        }
      }
    }

  for(const auto& id : removedStringIds) {
    const std::string upper = toUpperSuffix(id);
    removedOuKeys.insert(upper);
    removedUiStringKeys.insert(upper);
    }

  for(const auto& [id, entry] : registry.strings()) {
    const bool modAdded = (entry.ownerMod != "base_gothic" && entry.ownerMod != "gothic");
    const bool patched  = patchedStringIds.contains(id);
    if(!patched && !modAdded)
      continue;
    const std::string upper = toUpperSuffix(id);
    if(entry.category == "ui" || entry.category == "general")
      patchedUiStringKeys[upper] = id;
    if(entry.category == "ou" || entry.category == "general" ||
       OutputUnits::originalBlock(dialogs, dialogNames, upper) != nullptr) {
      patchedOuKeys[upper] = id;
      if(!entry.disabled) {
        if(const auto* blk = OutputUnits::originalBlock(dialogs, dialogNames, upper)) {
          if(auto msg = OutputUnits::message(*blk))
            msg->text = std::string(resolvePatchedStringText(entry));
          }
        }
      }
    }

  if(!patchedUiStringKeys.empty() || !removedUiStringKeys.empty() || registry.rulesPatched()) {
    const auto& tr = registry.rules().transfer;
    const auto resolveNoticeText = [&](std::string_view mapKey, std::string_view fallbackSym) -> std::string_view {
      if(registry.rulesPatched()) {
        if(const auto it = tr.noticeKeys.find(std::string(mapKey)); it != tr.noticeKeys.end() && !it->second.empty()) {
          if(const auto* entry = registry.findString(it->second); entry != nullptr && !entry->disabled)
            return resolvePatchedStringText(*entry);
          if(const auto txt = tryItemRuntimeText(it->second))
            return *txt;
          }
        }
      return itemRuntimeText(fallbackSym);
      };
    const uint32_t goldRt = (goldInstance != 0 && goldInstance != uint32_t(-1))
                              ? goldInstance
                              : findItemInstance("ITMI_GOLD").value();
    inventoryTransferText = {
      goldRt,
      resolveNoticeText("gold_given",  "PRINT_GOLDGEGEBEN"),
      resolveNoticeText("gold_taken",  "PRINT_GOLDERHALTEN"),
      resolveNoticeText("item_given",  "PRINT_ADDON_GEGEBEN"),
      resolveNoticeText("item_taken",  "PRINT_ADDON_ERHALTEN"),
      resolveNoticeText("items_given", "PRINT_ITEMSGEGEBEN"),
      resolveNoticeText("items_taken", "PRINT_ITEMSERHALTEN"),
      registry.rulesPatched() ? tr.goldGivenY : itemRuntimeInt("YPOS_GOLDGIVEN"),
      registry.rulesPatched() ? tr.goldTakenY : itemRuntimeInt("YPOS_GOLDTAKEN"),
      registry.rulesPatched() ? tr.itemGivenY : itemRuntimeInt("YPOS_ITEMGIVEN"),
      registry.rulesPatched() ? tr.itemTakenY : itemRuntimeInt("YPOS_ITEMTAKEN")
      };
    inventoryTransferFont = itemRuntimeText("FONT_SCREENSMALL");
    if(bennetOre != nullptr) {
      bennetOre->notices = inventoryTransferText;
      bennetOre->font    = inventoryTransferFont;
      }
    }

  if(registry.rulesProgressionPatched() && !dialogsInfo.empty())
    refreshLessonCaptions(overriddenDescIds);
  }

void GameScript::refreshPatchedContent(const modkit::ContentRegistry& registry) {
  for(const auto& [runtimeId, baseRec] : baselineStockItems) {
    if(runtimeId == itemDefinitions.brokenEye)
      brokenEyePrepared = baseRec;
    else if(auto it = itemDefinitions.items.find(runtimeId); it != itemDefinitions.items.end())
      it->second = baseRec;
    if(runtimeId == goldInstance)
      goldTxt = baseRec.name;
    if(bennetOre != nullptr && runtimeId == 6928) {
      auto ore = std::make_shared<ItemInstance>();
      static_cast<ItemRecord&>(*ore) = baseRec;
      ore->setRecordIdentity(6928);
      bennetOre->ore = std::move(ore);
      }
    }
  for(const auto& [rtId, baseRoutine] : baselineStockRoutines) {
    if(auto it = routineDefinitions.routines.find(rtId); it != routineDefinitions.routines.end())
      it->second = baseRoutine;
    }
  for(const auto& [name, baseMob] : baselineStockMobActivities) {
    if(auto it = activityDefinitions.activities.find(name); it != activityDefinitions.activities.end())
      it->second = baseMob;
    }
  for(const auto& [name, basePt] : baselineStockPointActivities) {
    if(auto it = activityDefinitions.points.find(name); it != activityDefinitions.points.end())
      it->second = basePt;
    }
  for(const auto& [symId, basePhase] : baselineStockActivityPhases)
    activityDefinitions.phases.insert_or_assign(symId, basePhase);
  if(spells) {
    for(const auto& [name, baseSpell] : baselineStockSpells) {
      if(SpellRecord* rec = spells->findMutable(name))
        *rec = baseSpell;
      }
    }

  patchedItemRuntimeIds.clear();
  patchedSpellManaByRuntimeId.clear();
  disabledSpellRuntimeIds.clear();
  disabledItemRuntimeIds.clear();
  disabledNpcRuntimeIds.clear();
  patchedNpcFields.clear();
  patchedTradeFns.clear();
  relocatedTradeIds.clear();
  lastAppliedPatchedTrade = {};
  hasModAddedTrades = false;
  suppressedStockTrophies.clear();
  patchedTrophyIds.clear();
  hasModAddedTrophies = false;
  patchedPlacementIds.clear();
  patchedPlacementYawIds.clear();
  relocatedPlacementIds.clear();
  spawnedStockPlacementIds.clear();
  removedPlacementIds.clear();
  hasModAddedPlacements = false;
  guildsPatched = false;

  if(svm)
    svm->setContentRegistry(&registry, activeLocaleCode());

  struct PatchedFieldOp {
    std::string_view field;
    std::string_view op;
    };
  std::unordered_map<std::string, std::vector<PatchedFieldOp>> patchedItemFields;
  std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> patchedNpcFieldsByTarget;
  std::unordered_set<std::string> patchedItemIds;
  std::unordered_set<std::string> removedItemIds;
  std::unordered_set<std::string> removedNpcIds;
  std::unordered_set<std::string> patchedTradeIds;
  std::unordered_set<std::string> removedTradeIds;
  std::unordered_set<std::string> patchedTrophyIdSet;
  std::unordered_set<std::string> removedTrophyIdSet;
  std::unordered_set<std::string> patchedRoutineIds;
  std::unordered_set<std::string> removedRoutineIds;
  std::unordered_set<std::string> removedActivityIds;
  std::unordered_map<std::string, std::unordered_set<std::string>> patchedActivityFields;
  std::unordered_map<std::string, std::unordered_set<std::string>> patchedSpellFields;
  std::unordered_set<std::string> removedSpellIds;
  bool rulesPatched = false;
  bool hasGuildPatch = false;

  for(const auto& rec : registry.patchHistory()) {
    if(rec.domain == "items") {
      if(rec.op == "remove") {
        removedItemIds.insert(rec.targetId);
        } else {
        patchedItemIds.insert(rec.targetId);
        if(rec.op != "disable")
          patchedItemFields[rec.targetId].push_back(PatchedFieldOp{rec.field, rec.op});
        }
      } else if(rec.domain == "npcs") {
      if(rec.op == "remove")
        removedNpcIds.insert(rec.targetId);
      else if(rec.op != "disable")
        patchedNpcFieldsByTarget[rec.targetId].emplace_back(rec.field, rec.op);
      } else if(rec.domain == "trades") {
      if(rec.op == "remove")
        removedTradeIds.insert(rec.targetId);
      else {
        patchedTradeIds.insert(rec.targetId);
        if(rec.op != "disable" && (rec.field == "trader_id" || rec.field.empty()))
          relocatedTradeIds.insert(rec.targetId);
        }
      } else if(rec.domain == "trophies") {
      if(rec.op == "remove")
        removedTrophyIdSet.insert(rec.targetId);
      else
        patchedTrophyIdSet.insert(rec.targetId);
      } else if(rec.domain == "placements") {
      if(rec.op == "remove") {
        removedPlacementIds.insert(rec.targetId);
        } else {
        patchedPlacementIds.insert(rec.targetId);
        if(rec.op != "disable" && rec.field == "yaw")
          patchedPlacementYawIds.insert(rec.targetId);
        if(rec.op != "disable" && rec.field == "world_id")
          relocatedPlacementIds.insert(rec.targetId);
        }
      } else if(rec.domain == "routines") {
      if(rec.op == "remove")
        removedRoutineIds.insert(rec.targetId);
      else
        patchedRoutineIds.insert(rec.targetId);
      } else if(rec.domain == "activities") {
      if(rec.op == "remove")
        removedActivityIds.insert(rec.targetId);
      else
        patchedActivityFields[rec.targetId].insert(rec.field);
      } else if(rec.domain == "spells") {
      if(rec.op == "remove")
        removedSpellIds.insert(rec.targetId);
      else if(rec.op != "disable")
        patchedSpellFields[rec.targetId].insert(rec.field);
      } else if(rec.domain == "rules") {
      rulesPatched = true;
      } else if(rec.domain == "guilds") {
      hasGuildPatch = true;
      }
    }

  for(auto& [targetId, fields] : patchedNpcFieldsByTarget) {
    if(const auto* arch = registry.findNpc(targetId)) {
      if(!arch->disabled && arch->runtimeId < modkit::ContentRegistry::ModNpcIdBase)
        patchedNpcFields[arch->runtimeId] = std::move(fields);
      }
    }

  auto toUpperSuffix = [](std::string_view canonicalId) {
    const size_t colon = canonicalId.find(':');
    const std::string_view suffix = (colon != std::string_view::npos) ? canonicalId.substr(colon + 1) : canonicalId;
    std::string out;
    out.reserve(suffix.size());
    for(char c : suffix)
      out.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    return out;
    };

  if(const auto* catalog = baseNativeCatalog()) {
    for(const auto& id : removedItemIds) {
      if(const auto* ident = NativeBaseCatalog::findIdentity(catalog->identities.items, toUpperSuffix(id)))
        disabledItemRuntimeIds.insert(ident->id);
      }
    for(const auto& id : removedNpcIds) {
      if(const auto* ident = NativeBaseCatalog::findIdentity(catalog->identities.npcs, toUpperSuffix(id)))
        disabledNpcRuntimeIds.insert(ident->id);
      }
    }
  for(const auto& [id, npc] : registry.npcs()) {
    (void)id;
    if(npc.disabled)
      disabledNpcRuntimeIds.insert(npc.runtimeId);
    }
  for(const auto& [id, item] : registry.items()) {
    (void)id;
    if(item.disabled)
      disabledItemRuntimeIds.insert(item.runtimeId);
    }

  auto findStockRoutineEntry = [&](std::string_view canonicalId, const modkit::RoutineDef* rtn)
      -> std::unordered_map<uint32_t, RoutineDefinitionRuntime::Routine>::iterator {
    const std::string primary = toUpperSuffix(canonicalId);
    if(auto nIt = routineDefinitions.names.find(primary); nIt != routineDefinitions.names.end()) {
      if(auto rIt = routineDefinitions.routines.find(nIt->second); rIt != routineDefinitions.routines.end())
        return rIt;
      }
    if(rtn != nullptr && !rtn->npcId.empty()) {
      const std::string alt = toUpperSuffix(rtn->npcId);
      if(alt != primary) {
        if(auto nIt = routineDefinitions.names.find(alt); nIt != routineDefinitions.names.end()) {
          if(auto rIt = routineDefinitions.routines.find(nIt->second); rIt != routineDefinitions.routines.end())
            return rIt;
          }
        }
      }
    return routineDefinitions.routines.end();
    };

  auto clearStockRoutine = [&](std::string_view canonicalId, const modkit::RoutineDef* rtn) {
    auto rIt = findStockRoutineEntry(canonicalId, rtn);
    if(rIt == routineDefinitions.routines.end())
      return;
    baselineStockRoutines.try_emplace(rIt->first, rIt->second);
    rIt->second.rows.clear();
    };

  for(const auto& id : removedRoutineIds)
    clearStockRoutine(id, registry.findRoutine(id));
  for(const auto& [id, rtn] : registry.routines()) {
    if(rtn.disabled)
      clearStockRoutine(id, &rtn);
    }

  // Rebuild declarative M5c routine/activity runtime (mod-added states/routines + patched wake/window overrides)
  patchedActivityLoopIds.clear();
  patchedMonsterWindowLoopIds.clear();
  if(const auto* catalog = baseNativeCatalog()) {
    auto stockStateResolver = [catalog](std::string_view upperName)
        -> std::optional<modkit::RpgRoutineRuntime::StockStateIds> {
      for(const auto& st : catalog->states) {
        if(st.name == upperName) {
          modkit::RpgRoutineRuntime::StockStateIds ids;
          ids.init = st.id;
          ids.loop = st.loop.value_or(0);
          ids.end  = st.end.value_or(0);
          return ids;
          }
        }
      return std::nullopt;
      };
    modRoutineRuntime.rebuild(&registry, stockStateResolver, false);
    } else {
    modRoutineRuntime.rebuild(&registry, {}, false);
    }

  if(const auto* catalog = baseNativeCatalog()) {
    for(const auto& id : patchedRoutineIds) {
      const auto* rtn = registry.findRoutine(id);
      if(rtn == nullptr || rtn->disabled)
        continue;
      auto rIt = findStockRoutineEntry(id, rtn);
      if(rIt == routineDefinitions.routines.end())
        continue;
      baselineStockRoutines.try_emplace(rIt->first, rIt->second);
      std::vector<RoutineDefinitionRuntime::Row> nextRows;
      nextRows.reserve(rtn->rows.size());
      for(const auto& srcRow : rtn->rows) {
        const std::string upperState = toUpperSuffix(srcRow.stateId);
        std::optional<uint32_t> resolvedState;
        for(const auto& st : catalog->states) {
          if(st.name == upperState) {
            resolvedState = st.id;
            break;
            }
          }
        if(!resolvedState.has_value()) {
          if(const ScriptFn modSt = modRoutineRuntime.findStateInit(srcRow.stateId); modSt.isValid())
            resolvedState = uint32_t(modSt.ptr);
          }
        if(!resolvedState.has_value())
          continue;
        RoutineDefinitionRuntime::Row dstRow;
        dstRow.startHour   = srcRow.startHour;
        dstRow.startMinute = srcRow.startMinute;
        dstRow.endHour     = srcRow.endHour;
        dstRow.endMinute   = srcRow.endMinute;
        dstRow.state       = *resolvedState;
        dstRow.waypoint    = srcRow.waypoint;
        nextRows.push_back(std::move(dstRow));
        }
      rIt->second.rows = std::move(nextRows);
      }
    }

  for(const auto& id : patchedItemIds) {
    const auto* arch = registry.findItem(id);
    if(arch == nullptr)
      continue;
    if(arch->disabled) {
      disabledItemRuntimeIds.insert(arch->runtimeId);
      continue;
      }
    if(arch->runtimeId < modkit::ContentRegistry::ModItemIdBase) {
      const bool isBrokenEye = (arch->runtimeId == itemDefinitions.brokenEye);
      auto defIt = isBrokenEye ? itemDefinitions.items.end() : itemDefinitions.items.find(arch->runtimeId);
      if(!isBrokenEye && defIt == itemDefinitions.items.end())
        continue;
      if(!baselineStockItems.contains(arch->runtimeId))
        baselineStockItems.emplace(arch->runtimeId, isBrokenEye ? brokenEyePrepared : defIt->second);
      ItemRecord& dst = isBrokenEye ? brokenEyePrepared : defIt->second;
      if(auto fIt = patchedItemFields.find(id); fIt != patchedItemFields.end()) {
        for(const auto& fo : fIt->second)
          overlayPatchedItemField(dst, arch->record, fo.field, fo.op);
        }
      patchedItemRuntimeIds.insert(arch->runtimeId);
      if(arch->runtimeId == goldInstance)
        goldTxt = dst.name;
      if(bennetOre != nullptr && arch->runtimeId == 6928) {
        auto ore = std::make_shared<ItemInstance>();
        static_cast<ItemRecord&>(*ore) = dst;
        ore->setRecordIdentity(6928);
        bennetOre->ore = std::move(ore);
        }
      }
    }

  if(registry.hasGuildRules()) {
    const auto& gr = registry.guildRules();
    guildsPatched = hasGuildPatch || !gr.guilds.empty();
    rpgGuildTable.rebuild(&gr);
    bool anyHasValues = false;
    for(const auto& g : gr.guilds) {
      if(g.hasValues) {
        anyHasValues = true;
        break;
        }
      }
    *cGuildVal = anyHasValues ? rpgGuildTable.guildValues() : baselineGuildVal;
    gilCount   = rpgGuildTable.guildCount();
    gilTblSize = rpgGuildTable.tableSize();
    gilAttitudes = rpgGuildTable.attitudes();
    if(gilAttitudes.size() != gilCount * gilCount)
      gilAttitudes.resize(gilCount * gilCount, ATT_HOSTILE);
    } else {
    guildsPatched = false;
    rpgGuildTable.rebuild(nullptr);
    *cGuildVal = baselineGuildVal;
    }

  if(rulesPatched || registry.hasCustomRules()) {
    const auto& r = registry.rules();
    tradeValMult    = r.trade.sellMultiplier;
    tradeBuyMult    = r.trade.buyMultiplier;
    rangedChanceMin = r.combatFormula.rangedChanceMinDist;
    rangedChanceMax = r.combatFormula.rangedChanceMaxDist;
    if(!r.transfer.defaultLockpickItem.empty()) {
      if(const auto* arch = registry.findItem(r.transfer.defaultLockpickItem); arch != nullptr && arch->runtimeId != 0)
        lockPickInstance = arch->runtimeId;
      }
    if(!r.trade.currencyItem.empty()) {
      if(const auto* arch = registry.findItem(r.trade.currencyItem); arch != nullptr && arch->runtimeId != 0) {
        goldInstance = arch->runtimeId;
        if(auto defIt = itemDefinitions.items.find(goldInstance); defIt != itemDefinitions.items.end())
          goldTxt = defIt->second.name;
        else
          goldTxt = arch->record.name;
        }
      }
    } else {
    tradeValMult    = g2DefaultRules.trade.sellMultiplier;
    tradeBuyMult    = g2DefaultRules.trade.buyMultiplier;
    rangedChanceMin = g2DefaultRules.combatFormula.rangedChanceMinDist;
    rangedChanceMax = g2DefaultRules.combatFormula.rangedChanceMaxDist;
    if(const auto lockOpt = findItemInstance("ITKE_LOCKPICK"))
      lockPickInstance = *lockOpt;
    }

  if(registry.rulesProgressionPatched() || bool(levelUpFn)) {
    nativeExternals.insert_or_assign("B_GIVEPLAYERXP",
      storygraph::makeNativeInternal(std::function<void(int32_t)>{[this](int32_t addXp) {
        executeNativeGivePlayerXp(addXp);
        }}));
    } else {
    nativeExternals.erase("B_GIVEPLAYERXP");
    }

  if(registry.rulesProgressionPatched()) {
    using Actor = std::shared_ptr<daedalus::INpc>;
    nativeExternals.insert_or_assign("B_GETLEARNCOSTATTRIBUTE",
      storygraph::makeNativeInternal(std::function<int32_t(Actor, int32_t)>{
        [this](Actor oth, int32_t attribut) {
          return evalNativeLearnCostAttribute(oth, attribut);
          }}));
    nativeExternals.insert_or_assign("B_GETLEARNCOSTTALENT",
      storygraph::makeNativeInternal(std::function<int32_t(Actor, int32_t, int32_t)>{
        [this](Actor oth, int32_t talent, int32_t skill) {
          return evalNativeLearnCostTalent(oth, talent, skill);
          }}));
    } else {
    nativeExternals.erase("B_GETLEARNCOSTATTRIBUTE");
    nativeExternals.erase("B_GETLEARNCOSTTALENT");
    }

  refreshPatchedDialogs(registry);

  for(const auto& [id, trade] : registry.trades()) {
    const bool modAdded = (trade.ownerMod != "base_gothic" && trade.ownerMod != "gothic");
    if(modAdded)
      hasModAddedTrades = true;
    if(!patchedTradeIds.contains(id) && !modAdded)
      continue;
    std::string upperFn;
    if(!trade.functionName.empty()) {
      upperFn.reserve(trade.functionName.size());
      for(char c : trade.functionName)
        upperFn.push_back(char(std::toupper(static_cast<unsigned char>(c))));
      } else {
      upperFn = toUpperSuffix(id);
      }
    if(!upperFn.empty())
      patchedTradeFns[upperFn] = id;
    }
  for(const auto& id : removedTradeIds) {
    const std::string upperFn = toUpperSuffix(id);
    if(!upperFn.empty())
      patchedTradeFns[upperFn] = std::string{};
    }
  for(const auto& [upperFn, tradeId] : patchedTradeFns) {
    (void)tradeId;
    using Actor = std::shared_ptr<daedalus::INpc>;
    nativeExternals.insert_or_assign(upperFn, storygraph::makeNativeInternal(std::function<void(Actor)>{
      [this, upperFn](const Actor& actor) {
        applyPatchedTradesForTrader(actor, upperFn);
        }
      }));
    }
  if(!relocatedTradeIds.empty())
    hasModAddedTrades = true;

  auto suppressStockTrophyById = [&](std::string_view canonicalId) {
    if(!nativeDeathTrophies)
      return;
    const size_t colon = canonicalId.find(':');
    const std::string_view local = (colon != std::string_view::npos) ? canonicalId.substr(colon + 1) : canonicalId;
    if(!local.starts_with("trophy_"))
      return;
    const std::string_view rest = local.substr(7);
    auto parseUInt = [](std::string_view s, size_t& out) -> bool {
      if(s.empty())
        return false;
      size_t val = 0;
      for(char c : s) {
        if(c < '0' || c > '9')
          return false;
        val = val * 10 + size_t(c - '0');
        }
      out = val;
      return true;
      };
    if(rest.starts_with("taught_")) {
      const std::string_view tail = rest.substr(7);
      const size_t sep = tail.find('_');
      size_t talIdx = 0, rowIdx = 0;
      if(sep != std::string_view::npos && parseUInt(tail.substr(0, sep), talIdx) && parseUInt(tail.substr(sep + 1), rowIdx)) {
        for(const auto& talent : nativeDeathTrophies->taught) {
          if(talent.index == talIdx && rowIdx < talent.trophies.size())
            suppressedStockTrophies.insert(&talent.trophies[rowIdx]);
          }
        }
      } else if(rest.starts_with("unconditional_")) {
      size_t rowIdx = 0;
      if(parseUInt(rest.substr(14), rowIdx) && rowIdx < nativeDeathTrophies->unconditional.size())
        suppressedStockTrophies.insert(&nativeDeathTrophies->unconditional[rowIdx]);
      } else if(rest.starts_with("rand_")) {
      const std::string_view tail = rest.substr(5);
      const size_t sep1 = tail.find('_');
      const size_t sep2 = (sep1 != std::string_view::npos) ? tail.find('_', sep1 + 1) : std::string_view::npos;
      size_t dIdx = 0, cIdx = 0, rIdx = 0;
      if(sep1 != std::string_view::npos && sep2 != std::string_view::npos &&
         parseUInt(tail.substr(0, sep1), dIdx) &&
         parseUInt(tail.substr(sep1 + 1, sep2 - sep1 - 1), cIdx) &&
         parseUInt(tail.substr(sep2 + 1), rIdx)) {
        if(dIdx < nativeDeathTrophies->randomized.size() &&
           cIdx < nativeDeathTrophies->randomized[dIdx].choices.size() &&
           rIdx < nativeDeathTrophies->randomized[dIdx].choices[cIdx].size()) {
          suppressedStockTrophies.insert(&nativeDeathTrophies->randomized[dIdx].choices[cIdx][rIdx]);
          }
        }
      }
    };

  for(const auto& id : patchedTrophyIdSet) {
    patchedTrophyIds.push_back(id);
    suppressStockTrophyById(id);
    }
  for(const auto& id : removedTrophyIdSet)
    suppressStockTrophyById(id);

  for(const auto& [id, trophy] : registry.trophies()) {
    (void)id;
    if(trophy.ownerMod != "base_gothic" && trophy.ownerMod != "gothic") {
      hasModAddedTrophies = true;
      break;
      }
    }

  for(const auto& [id, placement] : registry.placements()) {
    (void)id;
    if(placement.ownerMod != "base_gothic" && placement.ownerMod != "gothic") {
      hasModAddedPlacements = true;
      break;
      }
    }

  std::unordered_set<std::string> disabledUpperActivityNames;
  for(const auto& id : removedActivityIds)
    disabledUpperActivityNames.insert(toUpperSuffix(id));
  for(const auto& [id, act] : registry.activities()) {
    if(act.disabled)
      disabledUpperActivityNames.insert(toUpperSuffix(id));
    }
  if(!disabledUpperActivityNames.empty()) {
    for(auto it = activityDefinitions.phases.begin(); it != activityDefinitions.phases.end(); ) {
      if(disabledUpperActivityNames.contains(std::string(it->second.name))) {
        baselineStockActivityPhases.try_emplace(it->first, it->second);
        it = activityDefinitions.phases.erase(it);
        } else {
        ++it;
        }
      }
    }

  for(const auto& [id, fields] : patchedActivityFields) {
    const auto* act = registry.findActivity(id);
    if(act == nullptr || act->disabled)
      continue;
    const std::string upperName = toUpperSuffix(id);
    auto hasField = [&](std::string_view k) {
      return fields.contains("") || fields.contains(std::string(k));
      };
    auto hasGestures = [&]() {
      if(fields.contains(""))
        return true;
      for(const auto& f : fields) {
        if(f == "gestures" || f.starts_with("gestures.") || f.starts_with("gestures["))
          return true;
        }
      return false;
      };
    if(auto mIt = activityDefinitions.activities.find(upperName); mIt != activityDefinitions.activities.end()) {
      baselineStockMobActivities.try_emplace(upperName, mIt->second);
      auto& mob = mIt->second;
      if(hasField("scheme"))
        mob.scheme = act->scheme;
      if(hasField("approach"))
        mob.approach = (act->approach == "distance")
                         ? ActivityDefinitions::Approach::Distance
                         : ActivityDefinitions::Approach::NearestWaypoint;
      if(hasField("approach_distance"))
        mob.approachDistance = act->approachDistance;
      if(hasField("walk_mode"))
        mob.walkMode = act->walkMode;
      if(hasField("busy_body_state"))
        mob.busyBodyState = act->busyBodyState;
      if(hasField("perceptions_hook"))
        mob.perceptions = act->perceptionsHook;
      if(hasField("use_state"))
        mob.useState = act->useState;
      if(hasField("leave_state"))
        mob.leaveState = act->leaveState;
      if(hasField("loop_result"))
        mob.loopResult = act->loopResult;
      if(hasField("skip_approach_when_busy"))
        mob.skipApproachWhenBusy = act->skipApproachWhenBusy;
      if(hasField("required_item") || hasField("equip_item") || hasField("item_end_action") || hasField("end_item")) {
        auto resolveItemId = [&](std::string_view ref) -> int32_t {
          if(ref.empty())
            return 0;
          if(const auto* itemArch = registry.findItemBySymbolOrId(ref))
            return int32_t(itemArch->runtimeId);
          const size_t sym = findSymbolIndex(ref);
          return (sym != size_t(-1)) ? int32_t(sym) : 0;
          };
        if(!mob.item.has_value())
          mob.item = ActivityDefinitions::MobActivity::Item{};
        if(hasField("required_item"))
          mob.item->required = resolveItemId(act->requiredItem);
        if(hasField("equip_item"))
          mob.item->equip = act->equipItem;
        if(hasField("item_end_action")) {
          using End = ActivityDefinitions::MobActivity::Item::End;
          if(act->itemEndAction == "use")         mob.item->endAction = End::Use;
          else if(act->itemEndAction == "remove") mob.item->endAction = End::Remove;
          else                                    mob.item->endAction = End::None;
          }
        if(hasField("end_item"))
          mob.item->endItem = resolveItemId(act->endItem);
        if(mob.item->required == 0 && mob.item->endItem == 0 &&
           mob.item->endAction == ActivityDefinitions::MobActivity::Item::End::None)
          mob.item.reset();
        }
      if(hasField("roll_range")) {
        if(!mob.timer.has_value())
          mob.timer = ActivityDefinitions::MobActivity::Timer{};
        mob.timer->rollRange = act->rollRange;
        }
      if(hasField("roll_variable")) {
        if(!mob.timer.has_value())
          mob.timer = ActivityDefinitions::MobActivity::Timer{};
        mob.timer->rollVariable = act->rollVariable;
        }
      if(hasField("timer_seconds")) {
        if(!mob.timer.has_value())
          mob.timer = ActivityDefinitions::MobActivity::Timer{};
        mob.timer->timerSeconds = act->timerSeconds;
        }
      if(hasGestures() || hasField("gesture_thresholds")) {
        if(!mob.timer.has_value())
          mob.timer = ActivityDefinitions::MobActivity::Timer{};
        const auto prevGestures = std::move(mob.timer->gestures);
        mob.timer->gestures.clear();
        mob.timer->gestures.reserve(act->gestures.size());
        for(size_t i = 0; i < act->gestures.size(); ++i) {
          ActivityDefinitions::MobActivity::Timer::Gesture g;
          g.animation = act->gestures[i];
          if(i < act->gestureThresholds.size())
            g.throughRoll = act->gestureThresholds[i];
          else
            g.throughRoll = (i < prevGestures.size()) ? prevGestures[i].throughRoll : int32_t(i);
          mob.timer->gestures.push_back(std::move(g));
          }
        }
      } else if(auto pIt = activityDefinitions.points.find(upperName); pIt != activityDefinitions.points.end()) {
      baselineStockPointActivities.try_emplace(upperName, pIt->second);
      auto& pt = pIt->second;
      if(hasField("scheme"))
        pt.point = act->scheme;
      if(hasField("approach_distance"))
        pt.approachDistance = act->approachDistance;
      if(hasField("walk_mode"))
        pt.walkMode = act->walkMode;
      if(hasField("busy_body_state"))
        pt.enterBodyState = act->busyBodyState;
      if(hasField("leave_body_state"))
        pt.leaveBodyState = act->leaveBodyState;
      if(hasField("enter_animation"))
        pt.enterAnimation = act->enterAnimation;
      if(hasField("leave_animation"))
        pt.leaveAnimation = act->leaveAnimation;
      if(hasField("point_form")) {
        if(const auto f = modkit::RpgRoutineRuntime::parsePointForm(act->pointForm))
          pt.form = *f;
        }
      if(hasField("timer_seconds"))
        pt.timerSeconds = act->timerSeconds;
      if(hasField("roll_range"))
        pt.rollRange = std::max<int32_t>(0, act->rollRange);
      if(hasField("perceptions_hook"))
        pt.perceptions = act->perceptionsHook;
      if(hasField("initial_stage"))
        pt.initialStage = act->initialStage;
      if(hasField("walking_stage"))
        pt.walkingStage = act->walkingStage;
      if(hasField("arrived_stage"))
        pt.arrivedStage = act->arrivedStage;
      if(hasField("pose_stage"))
        pt.poseStage = act->poseStage;
      if(hasField("portal_event_function") || hasField("portal_roll_range") || hasField("portal_trigger_roll") ||
         hasField("portal_world") || hasField("portal_raven_dead") || hasField("portal_excluded_guild")) {
        if(hasField("portal_event_function") && act->portalEventFunction.empty()) {
          pt.portal.reset();
          } else {
          if(!pt.portal.has_value())
            pt.portal = ActivityDefinitions::PointActivity::PortalEvent{};
          if(hasField("portal_event_function"))
            pt.portal->function = act->portalEventFunction;
          if(hasField("portal_roll_range"))
            pt.portal->rollRange = std::max<int32_t>(0, act->portalRollRange);
          if(hasField("portal_trigger_roll"))
            pt.portal->triggerRoll = act->portalTriggerRoll;
          if(hasField("portal_world"))
            pt.portal->world = act->portalWorld;
          if(hasField("portal_raven_dead"))
            pt.portal->ravenDead = act->portalRavenDead;
          if(hasField("portal_excluded_guild"))
            pt.portal->excludedGuild = act->portalExcludedGuild;
          if(pt.portal->function.empty() || pt.portal->rollRange <= 0)
            pt.portal.reset();
          }
        }
      if(hasGestures() || hasField("gesture_reset_timers")) {
        pt.gestures.clear();
        pt.gestures.reserve(act->gestures.size());
        for(size_t i = 0; i < act->gestures.size(); ++i) {
          const bool reset = (i < act->gestureResetTimers.size()) ? act->gestureResetTimers[i] : pt.timed();
          pt.gestures.push_back(ActivityDefinitions::PointActivity::Gesture{act->gestures[i], reset});
          }
        }
      if(!pt.gestures.empty() && pt.rollRange > int32_t(pt.gestures.size()))
        pt.rollRange = int32_t(pt.gestures.size());
      }
    if(hasField("min_state_time") || hasField("wake_kind")) {
      if(const ScriptFn lp = modRoutineRuntime.findPhaseFunction(upperName + "_LOOP"); lp.isValid())
        patchedActivityLoopIds.insert(uint32_t(lp.ptr));
      }
    if(hasField("monster_window_start_aivar") || hasField("monster_window_end_aivar")) {
      if(const ScriptFn lp = modRoutineRuntime.findPhaseFunction(upperName + "_LOOP"); lp.isValid())
        patchedMonsterWindowLoopIds.insert(uint32_t(lp.ptr));
      }
    }

  auto markDisabledSpellByName = [&](std::string_view canonicalOrTag) {
    std::string tag = toUpperSuffix(canonicalOrTag);
    if(tag.starts_with("SPELL_"))
      tag.erase(0, 6);
    if(tag.empty())
      return;
    for(size_t i = 0; i < spellFxInstanceNames.size(); ++i) {
      const auto& fxName = spellFxInstanceNames[i];
      if(fxName.size() != tag.size())
        continue;
      bool eq = true;
      for(size_t j = 0; j < fxName.size(); ++j) {
        if(std::toupper(static_cast<unsigned char>(fxName[j])) != static_cast<unsigned char>(tag[j])) {
          eq = false;
          break;
          }
        }
      if(eq)
        disabledSpellRuntimeIds.insert(int32_t(i));
      }
    };
  for(const auto& id : removedSpellIds)
    markDisabledSpellByName(id);
  for(const auto& [id, sp] : registry.spells()) {
    if(!sp.disabled)
      continue;
    if(sp.runtimeId >= 0)
      disabledSpellRuntimeIds.insert(sp.runtimeId);
    markDisabledSpellByName(id);
    if(!sp.name.empty())
      markDisabledSpellByName(sp.name);
    }

  for(const auto& [id, fields] : patchedSpellFields) {
    const auto* sp = registry.findSpell(id);
    if(sp == nullptr || sp->disabled)
      continue;
    auto hasField = [&](std::string_view k) {
      return fields.contains("") || fields.contains(std::string(k));
      };
    if(hasField("cost_mana"))
      patchedSpellManaByRuntimeId[sp->runtimeId] = sp->costMana;
    if(!spells)
      continue;
    std::string key = toUpperSuffix(id);
    if(key.starts_with("SPELL_"))
      key.erase(0, 6);
    SpellRecord* rec = spells->findMutable(key);
    if(rec == nullptr && !sp->name.empty()) {
      key = toUpperSuffix(sp->name);
      if(key.starts_with("SPELL_"))
        key.erase(0, 6);
      rec = spells->findMutable(key);
      }
    if(rec == nullptr)
      continue;
    baselineStockSpells.try_emplace(key, *rec);
    if(hasField("damage"))
      rec->damage_per_level = sp->damage;
    if(hasField("damage_type")) {
      std::string dt;
      dt.reserve(sp->damageType.size());
      for(char c : sp->damageType)
        dt.push_back(char(std::tolower(static_cast<unsigned char>(c))));
      if(dt == "fire")         rec->damage_type = (1 << PROT_FIRE);
      else if(dt == "edge")    rec->damage_type = (1 << PROT_EDGE);
      else if(dt == "blunt")   rec->damage_type = (1 << PROT_BLUNT);
      else if(dt == "point")   rec->damage_type = (1 << PROT_POINT);
      else if(dt == "fly")     rec->damage_type = (1 << PROT_FLY);
      else if(dt == "barrier") rec->damage_type = (1 << PROT_BARRIER);
      else if(dt == "fall")    rec->damage_type = (1 << PROT_FALL);
      else                     rec->damage_type = (1 << PROT_MAGIC);
      }
    if(hasField("range"))
      rec->target_collect_range = int32_t(std::lround(std::max(0.f, sp->range)));
    }
  }

void GameScript::setLevelUpCallback(std::function<modkit::LevelUpHookResult(const modkit::LevelUpHookInput&)> fn) {
  levelUpFn = std::move(fn);
  const auto& registry = owner.contentRegistry();
  if(!registry.isFrozen())
    return;
  if(registry.rulesProgressionPatched() || bool(levelUpFn)) {
    nativeExternals.insert_or_assign("B_GIVEPLAYERXP",
      storygraph::makeNativeInternal(std::function<void(int32_t)>{[this](int32_t addXp) {
        executeNativeGivePlayerXp(addXp);
        }}));
    } else {
    nativeExternals.erase("B_GIVEPLAYERXP");
    }
  }
