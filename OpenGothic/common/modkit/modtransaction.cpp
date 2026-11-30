#include "modtransaction.h"

#include "contentregistry.h"

#include <map>
#include <set>
#include <tuple>

namespace modkit {

void TxPlan::addConsumeItem(EntityId entity, std::string itemId, uint32_t count,
                            std::optional<float> minQuality, std::optional<float> minTemperature) {
  Op op;
  op.kind           = OpKind::ConsumeItem;
  op.entity         = entity;
  op.strA           = std::move(itemId);
  op.count          = count;
  op.minQuality     = minQuality;
  op.minTemperature = minTemperature;
  ops.push_back(std::move(op));
  }

void TxPlan::addGiveItem(EntityId entity, std::string itemId, uint32_t count,
                         std::optional<ItemInstanceProps> props) {
  Op op;
  op.kind   = OpKind::GiveItem;
  op.entity = entity;
  op.strA   = std::move(itemId);
  op.count  = count;
  op.props  = std::move(props);
  ops.push_back(std::move(op));
  }

void TxPlan::addSetItemProps(EntityId entity, ItemUid uid, ItemInstanceProps props) {
  Op op;
  op.kind    = OpKind::SetItemProps;
  op.entity  = entity;
  op.itemUid = uid;
  op.props   = std::move(props);
  ops.push_back(std::move(op));
  }

void TxPlan::addModifyGold(EntityId entity, int64_t delta) {
  Op op;
  op.kind   = OpKind::ModifyGold;
  op.entity = entity;
  op.delta  = delta;
  ops.push_back(std::move(op));
  }

void TxPlan::addXp(EntityId entity, int32_t amount) {
  Op op;
  op.kind   = OpKind::AddXp;
  op.entity = entity;
  op.delta  = amount;
  ops.push_back(std::move(op));
  }

void TxPlan::addModifyAttr(EntityId entity, std::string attrName, int32_t delta) {
  Op op;
  op.kind   = OpKind::ModifyAttr;
  op.entity = entity;
  op.strA   = std::move(attrName);
  op.delta  = delta;
  ops.push_back(std::move(op));
  }

void TxPlan::addSetState(std::string key, ItemPropValue value) {
  Op op;
  op.kind     = OpKind::SetState;
  op.strA     = std::move(key);
  op.stateVal = std::move(value);
  ops.push_back(std::move(op));
  }

void TxPlan::addOnceKey(std::string key) {
  Op op;
  op.kind = OpKind::MarkOnce;
  op.strA = std::move(key);
  ops.push_back(std::move(op));
  }

void TxPlan::addEmitEvent(std::string eventName, std::map<std::string, ItemPropValue> payload) {
  Op op;
  op.kind    = OpKind::EmitEvent;
  op.strA    = std::move(eventName);
  op.payload = std::move(payload);
  ops.push_back(std::move(op));
  }

void TxPlan::addToast(std::string message) {
  Op op;
  op.kind = OpKind::Toast;
  op.strA = std::move(message);
  ops.push_back(std::move(op));
  }

void TxPlan::addQuestStart(std::string questId, std::string title, QuestSection section) {
  Op op;
  op.kind         = OpKind::QuestStart;
  op.strA         = std::move(questId);
  op.strB         = std::move(title);
  op.questSection = section;
  ops.push_back(std::move(op));
  }

void TxPlan::addQuestEntry(std::string questId, std::string entry) {
  Op op;
  op.kind = OpKind::QuestEntry;
  op.strA = std::move(questId);
  op.strB = std::move(entry);
  ops.push_back(std::move(op));
  }

void TxPlan::addQuestStatus(std::string questId, QuestStatus status) {
  Op op;
  op.kind        = OpKind::QuestStatusOp;
  op.strA        = std::move(questId);
  op.questStatus = status;
  ops.push_back(std::move(op));
  }

void TxPlan::addModifyReputation(std::string factionId, int32_t delta) {
  Op op;
  op.kind  = OpKind::ModifyReputation;
  op.strA  = std::move(factionId);
  op.delta = delta;
  ops.push_back(std::move(op));
  }

void TxPlan::addSetRoutine(EntityId entity, std::string routineName) {
  Op op;
  op.kind   = OpKind::SetRoutine;
  op.entity = entity;
  op.strA   = std::move(routineName);
  ops.push_back(std::move(op));
  }

void TxPlan::addEmitFact(ModFact fact) {
  Op op;
  op.kind = OpKind::EmitFact;
  op.fact = std::move(fact);
  ops.push_back(std::move(op));
  }

void TxPlan::addShowPanel(PanelSpec spec) {
  Op op;
  op.kind  = OpKind::ShowPanel;
  op.panel = std::move(spec);
  ops.push_back(std::move(op));
  }

void TxPlan::addClosePanel() {
  Op op;
  op.kind = OpKind::ClosePanel;
  ops.push_back(std::move(op));
  }

void TxPlan::addSetHud(HudWidgetSpec spec) {
  Op op;
  op.kind = OpKind::SetHud;
  op.hud  = std::move(spec);
  ops.push_back(std::move(op));
  }

void TxPlan::addRemoveHud(std::string hudId) {
  Op op;
  op.kind = OpKind::RemoveHud;
  op.strA = std::move(hudId);
  ops.push_back(std::move(op));
  }

bool TxPlan::hasPendingOnceKey(std::string_view key) const {
  for(const auto& op : ops) {
    if(op.kind == OpKind::MarkOnce && op.strA == key)
      return true;
    }
  return false;
  }

bool TxPlan::validate(const IWorldAdapter& world, const ContentRegistry& registry,
                      const ModStateStore& state, std::string& error) const {
  std::map<std::pair<uint64_t, std::string>, uint64_t> pendingConsumed;
  std::map<uint64_t, int64_t> pendingGoldDelta;
  std::set<std::string> pendingQuestsStarted;

  for(const auto& op : ops) {
    switch(op.kind) {
      case OpKind::ConsumeItem: {
        if(!world.entityExists(op.entity)) {
          error = "consume_item: entity does not exist";
          return false;
          }
        if(op.count == 0) {
          error = "consume_item: count must be > 0";
          return false;
          }
        const auto key = std::make_pair(op.entity.raw, op.strA);
        pendingConsumed[key] += op.count;
        const size_t avail = world.itemCount(op.entity, op.strA, op.minQuality, op.minTemperature);
        if(avail < pendingConsumed[key]) {
          error = "consume_item: insufficient '" + op.strA + "' (need " +
                  std::to_string(pendingConsumed[key]) + ", have " + std::to_string(avail) + ")";
          return false;
          }
        break;
        }
      case OpKind::GiveItem: {
        if(!world.entityExists(op.entity)) {
          error = "give_item: entity does not exist";
          return false;
          }
        if(op.count == 0) {
          error = "give_item: count must be > 0";
          return false;
          }
        if(registry.findItem(op.strA) == nullptr) {
          error = "give_item: unknown item '" + op.strA + "'";
          return false;
          }
        break;
        }
      case OpKind::SetItemProps: {
        if(!world.entityExists(op.entity)) {
          error = "set_item_props: entity does not exist";
          return false;
          }
        if(!op.itemUid.valid() || world.canonicalItemIdOf(op.entity, op.itemUid).empty()) {
          error = "set_item_props: item_uid not found on entity";
          return false;
          }
        break;
        }
      case OpKind::ModifyGold: {
        if(!world.entityExists(op.entity)) {
          error = "modify_gold: entity does not exist";
          return false;
          }
        pendingGoldDelta[op.entity.raw] += op.delta;
        const int64_t after = world.goldCount(op.entity) + pendingGoldDelta[op.entity.raw];
        if(after < 0) {
          error = "modify_gold: insufficient gold";
          return false;
          }
        break;
        }
      case OpKind::AddXp: {
        if(!world.entityExists(op.entity)) {
          error = "add_xp: entity does not exist";
          return false;
          }
        if(op.delta < 0) {
          error = "add_xp: amount must be >= 0";
          return false;
          }
        break;
        }
      case OpKind::ModifyAttr: {
        if(!world.entityExists(op.entity)) {
          error = "modify_attr: entity does not exist";
          return false;
          }
        if(op.strA != "hp" && op.strA != "hp_max" && op.strA != "mana" &&
           op.strA != "mana_max" && op.strA != "str" && op.strA != "dex") {
          error = "modify_attr: unsupported attribute '" + op.strA + "'";
          return false;
          }
        break;
        }
      case OpKind::SetState:
      case OpKind::MarkOnce:
      case OpKind::EmitEvent:
      case OpKind::Toast:
        break;
      case OpKind::QuestStart: {
        if(!ContentRegistry::isValidCanonicalId(op.strA)) {
          error = "quest_start: invalid quest ID '" + op.strA + "'";
          return false;
          }
        pendingQuestsStarted.insert(op.strA);
        break;
        }
      case OpKind::QuestEntry: {
        if(state.questState(op.strA) == nullptr && pendingQuestsStarted.find(op.strA) == pendingQuestsStarted.end()) {
          error = "quest_entry: quest '" + op.strA + "' is not started";
          return false;
          }
        if(op.strB.empty()) {
          error = "quest_entry: entry text cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::QuestStatusOp: {
        if(state.questState(op.strA) == nullptr && pendingQuestsStarted.find(op.strA) == pendingQuestsStarted.end()) {
          error = "quest_status: quest '" + op.strA + "' is not started";
          return false;
          }
        if(op.questStatus == QuestStatus::None) {
          error = "quest_status: status must be running/success/failed/obsolete";
          return false;
          }
        break;
        }
      case OpKind::ModifyReputation: {
        if(!ContentRegistry::isValidCanonicalId(op.strA)) {
          error = "modify_reputation: invalid faction ID '" + op.strA + "'";
          return false;
          }
        break;
        }
      case OpKind::SetRoutine: {
        if(!world.entityExists(op.entity)) {
          error = "set_routine: entity does not exist";
          return false;
          }
        if(op.strA.empty()) {
          error = "set_routine: routine name cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::EmitFact: {
        if(!op.fact.has_value() || op.fact->factId.empty() || op.fact->text.empty()) {
          error = "emit_fact: requires non-empty fact_id and text";
          return false;
          }
        break;
        }
      case OpKind::ShowPanel: {
        if(!op.panel.has_value() || !ContentRegistry::isValidCanonicalId(op.panel->id)) {
          error = "show_panel: requires canonical panel id ('mod:panel')";
          return false;
          }
        if(op.panel->title.empty()) {
          error = "show_panel: title cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::ClosePanel:
        break;
      case OpKind::SetHud: {
        if(!op.hud.has_value() || !ContentRegistry::isValidCanonicalId(op.hud->id)) {
          error = "set_hud: requires canonical hud id ('mod:hud')";
          return false;
          }
        const std::string prefix = ownerMod + ":";
        if(op.hud->id.rfind(prefix, 0) != 0) {
          error = "set_hud: hud id '" + op.hud->id + "' must belong to namespace '" + ownerMod + "'";
          return false;
          }
        if(op.hud->visible && op.hud->title.empty() && op.hud->body.empty()) {
          error = "set_hud: visible hud widget requires title or body nodes";
          return false;
          }
        break;
        }
      case OpKind::RemoveHud: {
        if(!ContentRegistry::isValidCanonicalId(op.strA)) {
          error = "remove_hud: requires canonical hud id ('mod:hud')";
          return false;
          }
        const std::string prefix = ownerMod + ":";
        if(op.strA.rfind(prefix, 0) != 0) {
          error = "remove_hud: hud id '" + op.strA + "' must belong to namespace '" + ownerMod + "'";
          return false;
          }
        break;
        }
      }
    }
  return true;
  }

bool TxPlan::commit(IWorldAdapter& world, const ContentRegistry& registry, ModStateStore& state,
                    std::vector<ModEvent>& outEvents, std::vector<ItemUid>& outGivenUids,
                    std::string& error) const {
  if(!validate(world, registry, state, error))
    return false;

  for(const auto& op : ops) {
    switch(op.kind) {
      case OpKind::ConsumeItem:
        if(!world.consumeItem(op.entity, op.strA, op.count, op.minQuality, op.minTemperature)) {
          error = "commit failed during consume_item '" + op.strA + "'";
          return false;
          }
        break;
      case OpKind::GiveItem: {
        const ItemUid uid = world.giveItem(op.entity, op.strA, op.count, op.props);
        if(!uid.valid()) {
          error = "commit failed during give_item '" + op.strA + "'";
          return false;
          }
        outGivenUids.push_back(uid);
        break;
        }
      case OpKind::SetItemProps:
        if(op.props.has_value() && !world.setItemProps(op.entity, op.itemUid, *op.props)) {
          error = "commit failed during set_item_props";
          return false;
          }
        break;
      case OpKind::ModifyGold:
        if(!world.modifyGold(op.entity, op.delta)) {
          error = "commit failed during modify_gold";
          return false;
          }
        break;
      case OpKind::AddXp:
        if(!world.addXp(op.entity, int32_t(op.delta))) {
          error = "commit failed during add_xp";
          return false;
          }
        break;
      case OpKind::ModifyAttr:
        if(!world.modifyAttr(op.entity, op.strA, int32_t(op.delta))) {
          error = "commit failed during modify_attr";
          return false;
          }
        break;
      case OpKind::SetState:
        state.set(ownerMod, op.strA, op.stateVal);
        break;
      case OpKind::MarkOnce:
        state.markOnceKey(ownerMod, op.strA);
        break;
      case OpKind::EmitEvent:
        outEvents.push_back(ModEvent{op.strA, op.payload});
        break;
      case OpKind::Toast:
        world.showToast(op.strA);
        break;
      case OpKind::QuestStart: {
        std::string title   = op.strB;
        QuestSection sec    = op.questSection;
        std::string initEnt;
        if(const auto* def = registry.findQuest(op.strA)) {
          if(title.empty())
            title = def->title;
          sec     = def->section;
          initEnt = def->initialEntry;
          }
        const uint64_t nowMs = world.gameTimeMs();
        auto& q = state.startQuest(op.strA, title, sec, ownerMod, nowMs);
        if(!initEnt.empty() && q.entries.empty())
          q.entries.push_back(initEnt);
        world.syncQuest(q, initEnt);
        world.notifyCatalogChanged();
        outEvents.push_back(ModEvent{"modkit:quest_changed", {
          {"quest_id", op.strA},
          {"status",   std::string(questStatusName(q.status))},
          }});
        break;
        }
      case OpKind::QuestEntry: {
        const uint64_t nowMs = world.gameTimeMs();
        state.addQuestEntry(op.strA, op.strB, nowMs);
        if(const auto* q = state.questState(op.strA)) {
          world.syncQuest(*q, op.strB);
          world.notifyCatalogChanged();
          }
        break;
        }
      case OpKind::QuestStatusOp: {
        const uint64_t nowMs = world.gameTimeMs();
        state.setQuestStatus(op.strA, op.questStatus, nowMs);
        if(const auto* q = state.questState(op.strA)) {
          world.syncQuest(*q, "");
          world.notifyCatalogChanged();
          outEvents.push_back(ModEvent{"modkit:quest_changed", {
            {"quest_id", op.strA},
            {"status",   std::string(questStatusName(q->status))},
            }});
          }
        break;
        }
      case OpKind::ModifyReputation: {
        const int32_t after = state.modifyReputation(op.strA, int32_t(op.delta));
        world.notifyCatalogChanged();
        outEvents.push_back(ModEvent{"modkit:reputation_changed", {
          {"faction_id", op.strA},
          {"delta",      int64_t(op.delta)},
          {"value",      int64_t(after)},
          }});
        break;
        }
      case OpKind::SetRoutine: {
        if(!world.setRoutine(op.entity, op.strA)) {
          error = "commit failed during set_routine '" + op.strA + "'";
          return false;
          }
        break;
        }
      case OpKind::EmitFact: {
        ModFact fact = *op.fact;
        fact.mod        = ownerMod;
        fact.gameTimeMs = world.gameTimeMs();
        if(fact.scope.empty())
          fact.scope = "global";
        state.recordFact(fact);
        world.notifyModFact(fact);
        outEvents.push_back(ModEvent{"modkit:fact_recorded", {
          {"fact_id", fact.factId},
          {"mod",     fact.mod},
          {"scope",   fact.scope},
          {"subject", fact.subject},
          {"text",    fact.text},
          }});
        break;
        }
      case OpKind::ShowPanel: {
        PanelSpec spec = *op.panel;
        spec.ownerMod = ownerMod;
        sanitizePanelSpec(spec);
        world.showPanel(spec);
        break;
        }
      case OpKind::ClosePanel:
        world.closePanel();
        break;
      case OpKind::SetHud: {
        HudWidgetSpec spec = *op.hud;
        spec.ownerMod = ownerMod;
        sanitizeHudSpec(spec);
        world.setHudWidget(spec);
        break;
        }
      case OpKind::RemoveHud:
        world.removeHudWidget(op.strA);
        break;
      }
    }
  return true;
  }

} // namespace modkit
