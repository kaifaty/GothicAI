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

bool TxPlan::hasPendingOnceKey(std::string_view key) const {
  for(const auto& op : ops) {
    if(op.kind == OpKind::MarkOnce && op.strA == key)
      return true;
    }
  return false;
  }

bool TxPlan::validate(const IWorldAdapter& world, const ContentRegistry& registry,
                      const ModStateStore& /*state*/, std::string& error) const {
  std::map<std::pair<uint64_t, std::string>, uint64_t> pendingConsumed;
  std::map<uint64_t, int64_t> pendingGoldDelta;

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
      }
    }
  return true;
  }

} // namespace modkit
