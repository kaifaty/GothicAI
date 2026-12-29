#include "modtransaction.h"
#include "component.h"

#include "contentregistry.h"
#include "rpg_story.h"

#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace modkit {

namespace {

constexpr float kMaxWaterFlowCmS   = 1.0e5f;
constexpr float kMaxWaterRateCmS   = 1.0e5f;
constexpr float kMaxWaterViscosity = 1.0e4f;
constexpr float kMaxWaterCoordCm   = 1.0e6f;

bool validateWaterOpBounds(const TxWaterOp& op, std::string& error) {
  if(op.hasLevel) {
    if(!std::isfinite(op.level)) {
      error = "set_water_level: level must be finite";
      return false;
      }
    if(std::abs(op.level) > kMaxWaterCoordCm) {
      error = "set_water_level: level magnitude exceeds max coordinate limit (1000000 cm)";
      return false;
      }
    }
  if(op.hasFlow) {
    if(!std::isfinite(op.flow.x) || !std::isfinite(op.flow.y) || !std::isfinite(op.flow.z)) {
      error = "water flow must be a finite vec3";
      return false;
      }
    if(std::fabs(op.flow.x) > kMaxWaterFlowCmS ||
       std::fabs(op.flow.y) > kMaxWaterFlowCmS ||
       std::fabs(op.flow.z) > kMaxWaterFlowCmS) {
      error = "water flow magnitude exceeds max limit (100000 cm/s)";
      return false;
      }
    }
  if(op.hasViscosity) {
    if(!std::isfinite(op.viscosity) || op.viscosity < 0.f) {
      error = "set_water_viscosity: viscosity must be finite and >= 0";
      return false;
      }
    if(op.viscosity > kMaxWaterViscosity) {
      error = "set_water_viscosity: viscosity exceeds max limit (10000)";
      return false;
      }
    }
  if(op.hasRate) {
    if(!std::isfinite(op.rate) || op.rate < 0.f) {
      error = "water port rate must be finite and >= 0";
      return false;
      }
    if(op.rate > kMaxWaterRateCmS) {
      error = "water port rate exceeds max limit (100000 cm/s)";
      return false;
      }
    }
  if(op.hasRadius) {
    if(!std::isfinite(op.radius) || op.radius <= 0.f) {
      error = "water port radius must be finite and > 0";
      return false;
      }
    if(op.radius > kMaxWaterCoordCm) {
      error = "water port radius exceeds max coordinate limit (1000000 cm)";
      return false;
      }
    }
  return true;
  }

} // namespace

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

void TxPlan::addSetState(std::string key, ItemPropValue value, std::string scope) {
  Op op;
  op.kind = OpKind::Package;
  op.command.action = PackageCommand::SetState{std::move(key), std::move(value), std::move(scope)};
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

void TxPlan::addSpawnNpc(std::string archetypeId, std::optional<Vec3f> pos, std::string waypoint) {
  Op op;
  op.kind = OpKind::SpawnNpc;
  op.strA = std::move(archetypeId);
  op.pos  = pos;
  op.strB = std::move(waypoint);
  ops.push_back(std::move(op));
  }

void TxPlan::addDespawnNpc(EntityId entity) {
  Op op;
  op.kind   = OpKind::DespawnNpc;
  op.entity = entity;
  ops.push_back(std::move(op));
  }

void TxPlan::addSpawnItem(std::string itemId, Vec3f pos, uint32_t count) {
  Op op;
  op.kind  = OpKind::SpawnItem;
  op.strA  = std::move(itemId);
  op.pos   = pos;
  op.count = count;
  ops.push_back(std::move(op));
  }

void TxPlan::addTeleport(EntityId entity, std::optional<Vec3f> pos, std::string waypoint, std::optional<float> yaw) {
  Op op;
  op.kind   = OpKind::Teleport;
  op.entity = entity;
  op.pos    = pos;
  op.strA   = std::move(waypoint);
  op.yaw    = yaw;
  ops.push_back(std::move(op));
  }

void TxPlan::addSetTime(int32_t hour, int32_t minute) {
  Op op;
  op.kind = OpKind::Package;
  op.command.action = PackageCommand::SetTime{hour,minute};
  ops.push_back(std::move(op));
  }

void TxPlan::addSetWeather(std::string weather) {
  Op op;
  op.kind = OpKind::SetWeather;
  op.strA = std::move(weather);
  ops.push_back(std::move(op));
  }

void TxPlan::addSetCameraMode(std::string mode) {
  Op op;
  op.kind = OpKind::SetCameraMode;
  op.strA = std::move(mode);
  ops.push_back(std::move(op));
  }

void TxPlan::addPlaySound(std::string soundName, std::optional<Vec3f> pos) {
  Op op;
  op.kind = OpKind::PlaySound;
  op.strA = std::move(soundName);
  op.pos  = pos;
  ops.push_back(std::move(op));
  }

void TxPlan::addApplyStatus(EntityId target, std::string statusId, EntityId source,
                            uint64_t durationMs, float magnitude) {
  Op op;
  op.kind         = OpKind::ApplyStatus;
  op.entity       = target;
  op.sourceEntity = source;
  op.strA         = std::move(statusId);
  op.uint64A      = durationMs;
  op.floatA       = magnitude;
  ops.push_back(std::move(op));
  }

void TxPlan::addRemoveStatus(EntityId target, std::string statusId) {
  Op op;
  op.kind   = OpKind::RemoveStatus;
  op.entity = target;
  op.strA   = std::move(statusId);
  ops.push_back(std::move(op));
  }

void TxPlan::addDispelStatus(EntityId target, uint32_t tagMask) {
  Op op;
  op.kind    = OpKind::DispelStatus;
  op.entity  = target;
  op.tagMask = tagMask;
  ops.push_back(std::move(op));
  }

void TxPlan::addModifyTalent(EntityId entity, int32_t talentId, int32_t delta) {
  Op op;
  op.kind   = OpKind::ModifyTalent;
  op.entity = entity;
  op.intA   = talentId;
  op.delta  = delta;
  ops.push_back(std::move(op));
  }

void TxPlan::addPlayVfx(std::string fxName, EntityId origin, EntityId target,
                        int32_t level, int32_t damage, int32_t damageType, bool isProjectile) {
  Op op;
  op.kind         = OpKind::PlayVfx;
  op.strA         = std::move(fxName);
  op.sourceEntity = origin;
  op.entity       = target;
  op.intA         = level;
  op.intB         = damage;
  op.intC         = damageType;
  op.boolA        = isProjectile;
  ops.push_back(std::move(op));
  }

void TxPlan::addPlayAnim(EntityId entity, std::string animName) {
  Op op;
  op.kind   = OpKind::PlayAnim;
  op.entity = entity;
  op.strA   = std::move(animName);
  ops.push_back(std::move(op));
  }

void TxPlan::addStandup(EntityId entity, bool forceQuick) {
  Op op;
  op.kind   = OpKind::Standup;
  op.entity = entity;
  op.boolA  = forceQuick;
  ops.push_back(std::move(op));
  }

void TxPlan::addPrintScreen(std::string message, int32_t posX, int32_t posY,
                            std::string font, int32_t timeSec) {
  Op op;
  op.kind  = OpKind::PrintScreen;
  op.strA  = std::move(message);
  op.strB  = std::move(font);
  op.intA  = posX;
  op.intB  = posY;
  op.intC  = timeSec;
  ops.push_back(std::move(op));
  }

void TxPlan::addShowDocument(DocumentOpenSpec spec) {
  Op op;
  op.kind     = OpKind::ShowDocument;
  op.document = std::move(spec);
  ops.push_back(std::move(op));
  }

void TxPlan::addTransformNpc(EntityId entity, std::string npcSymbol) {
  Op op;
  op.kind   = OpKind::TransformNpc;
  op.entity = entity;
  op.strA   = std::move(npcSymbol);
  ops.push_back(std::move(op));
  }

void TxPlan::addTransformBack(EntityId entity) {
  Op op;
  op.kind   = OpKind::TransformBack;
  op.entity = entity;
  ops.push_back(std::move(op));
  }

void TxPlan::addSetStoryFlag(std::string flagName, int32_t value) {
  Op op;
  op.kind = OpKind::SetStoryFlag;
  op.strA = std::move(flagName);
  op.intA = value;
  ops.push_back(std::move(op));
  }

void TxPlan::addAddStoryFlag(std::string flagName, int32_t delta) {
  Op op;
  op.kind = OpKind::AddStoryFlag;
  op.strA = std::move(flagName);
  op.intA = delta;
  ops.push_back(std::move(op));
  }

void TxPlan::addSetChapter(int32_t chapter) {
  Op op;
  op.kind = OpKind::SetChapter;
  op.intA = chapter;
  ops.push_back(std::move(op));
  }

void TxPlan::addMarkDialogKnown(std::string npcSymbol, std::string dialogId) {
  Op op;
  op.kind = OpKind::MarkDialogKnown;
  op.strA = std::move(npcSymbol);
  op.strB = std::move(dialogId);
  ops.push_back(std::move(op));
  }

void TxPlan::addOpenDoor() {
  ops.emplace_back().kind=OpKind::OpenDoor;
  }

void TxPlan::addComponentTimer(std::string event, uint32_t delay, std::string value) {
  auto& op=ops.emplace_back();
  op.kind=OpKind::ComponentTimer;
  op.strA=std::move(event);
  op.strB=std::move(value);
  op.count=delay;
  }

// Component callbacks have no world adapter. Validate the entire plan and
// retain it until the outer protected call has also returned successfully.
bool TxPlan::stageComponent(const ComponentType& type, ComponentUpdate& result, std::string& error) const {
  if(type.owner!=ownerMod || ops.size()>64) {
    error="invalid component owner or too many commands";
    return false;
    }
  ComponentUpdate staged;
  for(const auto& op:ops) {
    if(op.kind==OpKind::Package && std::holds_alternative<PackageCommand::SetState>(op.command.action)) {
      const auto& entry = std::get<PackageCommand::SetState>(op.command.action);
      auto field=type.state.find(entry.key);
      if(!entry.scope.empty() || field==type.state.end() || field->second.index()!=entry.value.index()) {
        error="unknown component field or wrong type: "+entry.key;
        return false;
        }
      staged.fields[entry.key]=entry.value;
      }
    else if(op.kind==OpKind::OpenDoor && type.openDoor)
      staged.openDoor=true;
    else if(op.kind==OpKind::ComponentTimer && type.schedule && type.events.contains(op.strA))
      staged.timers.push_back({op.strA,op.strB,op.count});
    else {
      error="undeclared component command or event";
      return false;
      }
    }
  result=std::move(staged);
  return true;
  }

void TxPlan::addFireTrigger(std::string triggerFn) {
  Op op;
  op.kind = OpKind::FireTrigger;
  op.strA = std::move(triggerFn);
  ops.push_back(std::move(op));
  }

void TxPlan::addPlayDialogLine(EntityId player, EntityId npc, DialogLineDef line) {
  Op op;
  op.kind         = OpKind::PlayDialogLine;
  op.sourceEntity = player;
  op.entity       = npc;
  op.dialogLine   = std::move(line);
  ops.push_back(std::move(op));
  }

void TxPlan::addSpawnItemAtPoint(std::string itemId, std::string waypoint, uint32_t count) {
  Op op;
  op.kind  = OpKind::SpawnItemAtPoint;
  op.strA  = std::move(itemId);
  op.strB  = std::move(waypoint);
  op.count = count;
  ops.push_back(std::move(op));
  }

void TxPlan::addPlayVideo(std::string videoName, bool skippable) {
  Op op;
  op.kind  = OpKind::PlayVideo;
  op.strA  = std::move(videoName);
  op.boolA = skippable;
  ops.push_back(std::move(op));
  }

void TxPlan::addCallStoryIr(std::string fnOrStepsJson, EntityId self, EntityId other,
                            std::vector<int32_t> intArgs, std::string npcSymbol) {
  Op op;
  op.kind         = OpKind::CallStoryIr;
  op.strA         = std::move(fnOrStepsJson);
  op.strB         = std::move(npcSymbol);
  op.sourceEntity = self;
  op.entity       = other;
  op.intArgs      = std::move(intArgs);
  ops.push_back(std::move(op));
  }

void TxPlan::addKillNpc(EntityId entity) {
  Op op;
  op.kind   = OpKind::KillNpc;
  op.entity = entity;
  ops.push_back(std::move(op));
  }

void TxPlan::addSetWaterLevel(std::string bodyId, float level,
                              std::optional<bool> persistent,
                              std::optional<std::string> world) {
  TxWaterOp wop;
  wop.kind          = TxWaterOp::Kind::SetLevel;
  wop.id            = std::move(bodyId);
  wop.world         = std::move(world);
  wop.hasLevel      = true;
  wop.level         = level;
  wop.hasPersistent = persistent.has_value();
  wop.persistent    = persistent.value_or(false);
  Op op;
  op.kind  = OpKind::WaterOp;
  op.count = uint32_t(waterOps.size());
  waterOps.push_back(std::move(wop));
  ops.push_back(std::move(op));
  }

void TxPlan::addSetWaterFlow(std::string bodyId, Vec3f flow,
                             std::optional<bool> persistent,
                             std::optional<std::string> world) {
  TxWaterOp wop;
  wop.kind          = TxWaterOp::Kind::SetFlow;
  wop.id            = std::move(bodyId);
  wop.world         = std::move(world);
  wop.hasFlow       = true;
  wop.flow          = flow;
  wop.hasPersistent = persistent.has_value();
  wop.persistent    = persistent.value_or(false);
  Op op;
  op.kind  = OpKind::WaterOp;
  op.count = uint32_t(waterOps.size());
  waterOps.push_back(std::move(wop));
  ops.push_back(std::move(op));
  }

void TxPlan::addSetWaterViscosity(std::string bodyId, float viscosity,
                                  std::optional<bool> persistent,
                                  std::optional<std::string> world) {
  TxWaterOp wop;
  wop.kind          = TxWaterOp::Kind::SetViscosity;
  wop.id            = std::move(bodyId);
  wop.world         = std::move(world);
  wop.hasViscosity  = true;
  wop.viscosity     = viscosity;
  wop.hasPersistent = persistent.has_value();
  wop.persistent    = persistent.value_or(false);
  Op op;
  op.kind  = OpKind::WaterOp;
  op.count = uint32_t(waterOps.size());
  waterOps.push_back(std::move(wop));
  ops.push_back(std::move(op));
  }

void TxPlan::addSetWaterSource(std::string sourceId,
                               std::optional<bool> enabled,
                               std::optional<float> rate,
                               std::optional<Vec3f> flow,
                               std::optional<float> radius,
                               std::optional<bool> persistent,
                               std::optional<std::string> world) {
  TxWaterOp wop;
  wop.kind          = TxWaterOp::Kind::SetSource;
  wop.id            = std::move(sourceId);
  wop.world         = std::move(world);
  wop.hasEnabled    = enabled.has_value();
  wop.enabled       = enabled.value_or(true);
  wop.hasRate       = rate.has_value();
  wop.rate          = rate.value_or(0.f);
  wop.hasFlow       = flow.has_value();
  wop.flow          = flow.value_or(Vec3f{});
  wop.hasRadius     = radius.has_value();
  wop.radius        = radius.value_or(0.f);
  wop.hasPersistent = persistent.has_value();
  wop.persistent    = persistent.value_or(false);
  Op op;
  op.kind  = OpKind::WaterOp;
  op.count = uint32_t(waterOps.size());
  waterOps.push_back(std::move(wop));
  ops.push_back(std::move(op));
  }

void TxPlan::addSetWaterSink(std::string sinkId,
                             std::optional<bool> enabled,
                             std::optional<float> rate,
                             std::optional<Vec3f> flow,
                             std::optional<float> radius,
                             std::optional<bool> persistent,
                             std::optional<std::string> world) {
  TxWaterOp wop;
  wop.kind          = TxWaterOp::Kind::SetSink;
  wop.id            = std::move(sinkId);
  wop.world         = std::move(world);
  wop.hasEnabled    = enabled.has_value();
  wop.enabled       = enabled.value_or(true);
  wop.hasRate       = rate.has_value();
  wop.rate          = rate.value_or(0.f);
  wop.hasFlow       = flow.has_value();
  wop.flow          = flow.value_or(Vec3f{});
  wop.hasRadius     = radius.has_value();
  wop.radius        = radius.value_or(0.f);
  wop.hasPersistent = persistent.has_value();
  wop.persistent    = persistent.value_or(false);
  Op op;
  op.kind  = OpKind::WaterOp;
  op.count = uint32_t(waterOps.size());
  waterOps.push_back(std::move(wop));
  ops.push_back(std::move(op));
  }

void TxPlan::addResetWaterBody(std::string bodyId, std::optional<std::string> world) {
  TxWaterOp wop;
  wop.kind  = TxWaterOp::Kind::ResetBody;
  wop.id    = std::move(bodyId);
  wop.world = std::move(world);
  Op op;
  op.kind  = OpKind::WaterOp;
  op.count = uint32_t(waterOps.size());
  waterOps.push_back(std::move(wop));
  ops.push_back(std::move(op));
  }

bool TxPlan::hasPendingOnceKey(std::string_view key) const {
  for(const auto& op : ops) {
    if(op.kind == OpKind::MarkOnce && op.strA == key)
      return true;
    }
  return false;
  }

std::vector<EntityId> TxPlan::xpTargets() const {
  std::vector<EntityId> out;
  for(const auto& op : ops) {
    if(op.kind == OpKind::AddXp && op.delta > 0 && op.entity.valid())
      out.push_back(op.entity);
    }
  return out;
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
           op.strA != "mana_max" && op.strA != "str" && op.strA != "dex" && op.strA != "lp") {
          error = "modify_attr: unsupported attribute '" + op.strA + "'";
          return false;
          }
        break;
        }
      case OpKind::Package:
        if(!op.command.validate(error)) return false;
        break;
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
      case OpKind::SpawnNpc: {
        if(op.strA.empty()) {
          error = "spawn_npc: archetype id cannot be empty";
          return false;
          }
        if(!op.pos.has_value() && op.strB.empty()) {
          error = "spawn_npc: requires position or waypoint";
          return false;
          }
        break;
        }
      case OpKind::DespawnNpc: {
        if(!world.entityExists(op.entity)) {
          error = "despawn_npc: entity does not exist";
          return false;
          }
        if(op.entity == world.heroId()) {
          error = "despawn_npc: cannot despawn hero";
          return false;
          }
        break;
        }
      case OpKind::SpawnItem: {
        if(op.count == 0) {
          error = "spawn_item: count must be > 0";
          return false;
          }
        if(registry.findItem(op.strA) == nullptr) {
          error = "spawn_item: unknown item '" + op.strA + "'";
          return false;
          }
        if(!op.pos.has_value()) {
          error = "spawn_item: position required";
          return false;
          }
        break;
        }
      case OpKind::Teleport: {
        if(!world.entityExists(op.entity)) {
          error = "teleport: entity does not exist";
          return false;
          }
        if(!op.pos.has_value() && op.strA.empty()) {
          error = "teleport: requires position or waypoint";
          return false;
          }
        if((op.yaw && !std::isfinite(*op.yaw)) || !world.canTeleport(op.entity,op.pos,op.strA)) {
          error = "teleport: destination unavailable for synchronous transaction";
          return false;
          }
        break;
        }
      case OpKind::SetWeather: {
        if(op.strA != "clear" && op.strA != "rain" && op.strA != "snow") {
          error = "set_weather: expected 'clear', 'rain', or 'snow'";
          return false;
          }
        break;
        }
      case OpKind::SetCameraMode: {
        if(op.strA != "normal" && op.strA != "first_person" && op.strA != "dialog" && op.strA != "free") {
          error = "set_camera_mode: expected 'normal', 'first_person', 'dialog', or 'free'";
          return false;
          }
        break;
        }
      case OpKind::PlaySound: {
        if(op.strA.empty()) {
          error = "play_sound: sound name cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::ApplyStatus: {
        if(!world.entityExists(op.entity)) {
          error = "apply_status: entity does not exist";
          return false;
          }
        if(op.strA.empty()) {
          error = "apply_status: status id cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::RemoveStatus: {
        if(!world.entityExists(op.entity)) {
          error = "remove_status: entity does not exist";
          return false;
          }
        if(op.strA.empty()) {
          error = "remove_status: status id cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::DispelStatus: {
        if(!world.entityExists(op.entity)) {
          error = "dispel_status: entity does not exist";
          return false;
          }
        if(op.tagMask == 0) {
          error = "dispel_status: non-empty status tag mask required";
          return false;
          }
        break;
        }
      case OpKind::ModifyTalent: {
        if(!world.entityExists(op.entity)) {
          error = "modify_talent: entity does not exist";
          return false;
          }
        if(op.intA < 0) {
          error = "modify_talent: talent id must be >= 0";
          return false;
          }
        break;
        }
      case OpKind::PlayVfx: {
        if(op.strA.empty()) {
          error = "play_vfx: fx name cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::PlayAnim: {
        if(!world.entityExists(op.entity)) {
          error = "play_anim: entity does not exist";
          return false;
          }
        if(op.strA.empty()) {
          error = "play_anim: anim name cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::Standup: {
        if(!world.entityExists(op.entity)) {
          error = "standup: entity does not exist";
          return false;
          }
        break;
        }
      case OpKind::PrintScreen:
        break;
      case OpKind::ShowDocument: {
        if(!op.document.has_value()) {
          error = "show_document: document spec missing";
          return false;
          }
        break;
        }
      case OpKind::TransformNpc: {
        if(!world.entityExists(op.entity)) {
          error = "transform_npc: entity does not exist";
          return false;
          }
        if(op.strA.empty()) {
          error = "transform_npc: npc symbol cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::TransformBack: {
        if(!world.entityExists(op.entity)) {
          error = "transform_back: entity does not exist";
          return false;
          }
        break;
        }
      case OpKind::SetStoryFlag:
      case OpKind::AddStoryFlag: {
        if(op.strA.empty()) {
          error = "story flag name cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::SetChapter: {
        if(op.intA < 1) {
          error = "set_chapter: chapter must be >= 1";
          return false;
          }
        break;
        }
      case OpKind::MarkDialogKnown: {
        if(op.strB.empty()) {
          error = "mark_dialog_known: dialog id cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::OpenDoor:
      case OpKind::ComponentTimer:
        error="component command outside a component handler";
        return false;
      case OpKind::FireTrigger: {
        if(op.strA.empty()) {
          error = "fire_trigger: trigger function/id cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::PlayDialogLine: {
        if(!op.dialogLine.has_value() || op.dialogLine->text.empty()) {
          error = "play_dialog_line: line text cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::SpawnItemAtPoint: {
        if(op.strA.empty() || op.strB.empty() || op.count == 0) {
          error = "spawn_item_at: item, waypoint, and positive count required";
          return false;
          }
        break;
        }
      case OpKind::PlayVideo: {
        if(op.strA.empty()) {
          error = "play_video: video name cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::CallStoryIr: {
        if(op.strA.empty()) {
          error = "call_story_ir: function name cannot be empty";
          return false;
          }
        break;
        }
      case OpKind::KillNpc: {
        if(!op.entity.valid() || !world.entityExists(op.entity)) {
          error = "kill_npc: invalid target entity";
          return false;
          }
        break;
        }
      case OpKind::WaterOp: {
        if(op.count >= waterOps.size()) {
          error = "water op index out of bounds";
          return false;
          }
        if(!validateWaterOpBounds(waterOps[op.count], error) ||
           !world.validateWaterOp(waterOps[op.count], registry, error))
          return false;
        break;
        }
      }
    }
  // Also validate any waterOps appended directly outside addSetWater* helpers.
  std::vector<bool> seenWater(waterOps.size(), false);
  for(const auto& op : ops) {
    if(op.kind == OpKind::WaterOp && op.count < waterOps.size())
      seenWater[op.count] = true;
    }
  for(size_t i = 0; i < waterOps.size(); ++i) {
    if(!seenWater[i] && (!validateWaterOpBounds(waterOps[i], error) ||
                         !world.validateWaterOp(waterOps[i], registry, error)))
      return false;
    }
  return true;
  }

bool TxPlan::commit(IWorldAdapter& world, const ContentRegistry& registry, ModStateStore& state,
                    std::vector<ModEvent>& outEvents, std::vector<ItemUid>& outGivenUids,
                    std::string& error, const StoryHooks& storyHooks) const {
  if(!validate(world, registry, state, error))
    return false;

  struct WaterRollbackGuard final {
    IWorldAdapter&        world;
    WaterRollbackSnapshot snap;
    bool                  committed = false;
    ~WaterRollbackGuard() {
      if(!committed && snap.valid)
        world.restoreWaterState(snap);
      }
    };
  WaterRollbackGuard waterGuard{world, !waterOps.empty() ? world.snapshotWaterState() : WaterRollbackSnapshot{}, false};

  std::vector<bool> appliedWater(waterOps.size(), false);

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
      case OpKind::Package:
        if(!op.command.apply(world,state,ownerMod,error)) return false;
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
        outEvents.push_back(RpgStoryRuntime::makeQuestChangedEvent(q, initEnt, "modkit:quest_changed"));
        outEvents.push_back(RpgStoryRuntime::makeQuestChangedEvent(q, initEnt, "quest.changed"));
        break;
        }
      case OpKind::QuestEntry: {
        const uint64_t nowMs = world.gameTimeMs();
        state.addQuestEntry(op.strA, op.strB, nowMs);
        if(const auto* q = state.questState(op.strA)) {
          world.syncQuest(*q, op.strB);
          world.notifyCatalogChanged();
          outEvents.push_back(RpgStoryRuntime::makeQuestChangedEvent(*q, op.strB, "quest.changed"));
          }
        break;
        }
      case OpKind::QuestStatusOp: {
        const uint64_t nowMs = world.gameTimeMs();
        state.setQuestStatus(op.strA, op.questStatus, nowMs);
        if(const auto* q = state.questState(op.strA)) {
          world.syncQuest(*q, "");
          world.notifyCatalogChanged();
          outEvents.push_back(RpgStoryRuntime::makeQuestChangedEvent(*q, {}, "modkit:quest_changed"));
          outEvents.push_back(RpgStoryRuntime::makeQuestChangedEvent(*q, {}, "quest.changed"));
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
      case OpKind::SpawnNpc: {
        const EntityId spawned = world.spawnNpc(op.strA, op.pos, op.strB);
        if(!spawned.valid()) {
          error = "commit failed during spawn_npc '" + op.strA + "'";
          return false;
          }
        outEvents.push_back(ModEvent{"modkit:npc_spawned", {
          {"entity",    int64_t(spawned.raw)},
          {"archetype", op.strA},
          }});
        break;
        }
      case OpKind::DespawnNpc:
        if(!world.despawnNpc(op.entity)) {
          error = "commit failed during despawn_npc";
          return false;
          }
        break;
      case OpKind::SpawnItem: {
        const ItemUid uid = world.spawnItem(op.strA, *op.pos, op.count);
        if(!uid.valid()) {
          error = "commit failed during spawn_item '" + op.strA + "'";
          return false;
          }
        outGivenUids.push_back(uid);
        break;
        }
      case OpKind::Teleport:
        if(!world.teleportEntity(op.entity, op.pos, op.strA, op.yaw)) {
          error = "commit failed during teleport";
          return false;
          }
        break;
      case OpKind::SetWeather:
        if(!world.setWeather(op.strA)) {
          error = "commit failed during set_weather";
          return false;
          }
        break;
      case OpKind::SetCameraMode:
        if(!world.setCameraMode(op.strA)) {
          error = "commit failed during set_camera_mode";
          return false;
          }
        break;
      case OpKind::PlaySound:
        world.playSound(op.strA, op.pos);
        break;
      case OpKind::ApplyStatus:
        world.applyStatus(op.entity, op.strA, op.sourceEntity, op.uint64A, op.floatA);
        break;
      case OpKind::RemoveStatus:
        world.removeStatus(op.entity, op.strA);
        break;
      case OpKind::DispelStatus:
        world.dispelStatusByTag(op.entity, op.tagMask);
        break;
      case OpKind::ModifyTalent:
        world.modifyTalent(op.entity, op.intA, int32_t(op.delta));
        break;
      case OpKind::PlayVfx:
        world.playVfx(op.strA, op.sourceEntity, op.entity, op.intA, op.intB, op.intC, op.boolA);
        break;
      case OpKind::PlayAnim:
        world.playAnim(op.entity, op.strA);
        break;
      case OpKind::Standup:
        world.standup(op.entity, op.boolA);
        break;
      case OpKind::PrintScreen:
        world.printScreen(op.strA, op.intA, op.intB, op.strB, op.intC);
        break;
      case OpKind::ShowDocument:
        if(!world.showDocument(*op.document)) {
          error = "commit failed during show_document";
          return false;
          }
        break;
      case OpKind::TransformNpc:
        world.transformNpc(op.entity, op.strA);
        break;
      case OpKind::TransformBack:
        world.transformBack(op.entity);
        break;
      case OpKind::SetStoryFlag:
        RpgStoryRuntime::setFlag(state, op.strA, op.intA);
        if(auto* sb = world.symbolBridge())
          sb->setInt(op.strA, op.intA);
        break;
      case OpKind::AddStoryFlag: {
        const int32_t next = RpgStoryRuntime::addFlag(state, op.strA, op.intA);
        if(auto* sb = world.symbolBridge())
          sb->setInt(op.strA, next);
        break;
        }
      case OpKind::SetChapter: {
        bool advanced = false;
        if(storyHooks.advanceChapter) {
          storyHooks.advanceChapter(op.intA);
          } else {
          const int32_t heroGuild = world.guild(world.heroId());
          advanced = RpgStoryRuntime::advanceChapterInStore(
            &registry, state, op.intA, heroGuild, world,
            [&](const ChapterBanner& b) {
              world.onChapterChanged(b.chapter, registry.findChapterByNumber(b.chapter));
              });
          }
        if(advanced) {
          outEvents.push_back(ModEvent{"modkit:chapter_changed", {
            {"chapter", int64_t(op.intA)},
            }});
          }
        break;
        }
      case OpKind::MarkDialogKnown:
        RpgStoryRuntime::markDialogKnown(state, op.strA, op.strB, ownerMod);
        break;
      case OpKind::OpenDoor:
      case OpKind::ComponentTimer:
        return false; // Rejected by validation.
      case OpKind::FireTrigger:
        world.fireTrigger(op.strA);
        break;
      case OpKind::PlayDialogLine: {
        std::vector<DialogLineDef> one{*op.dialogLine};
        world.playDialogLines(op.sourceEntity, op.entity, one);
        break;
        }
      case OpKind::SpawnItemAtPoint: {
        const ItemUid uid = world.spawnItemAtPoint(op.strA, op.strB, op.count);
        if(uid.valid())
          outGivenUids.push_back(uid);
        break;
        }
      case OpKind::PlayVideo:
        world.playVideo(op.strA, op.boolA);
        break;
      case OpKind::CallStoryIr: {
        std::string_view trimmed = op.strA;
        while(!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t' ||
                                   trimmed.front() == '\r' || trimmed.front() == '\n'))
          trimmed.remove_prefix(1);
        if(!trimmed.empty() && (trimmed.front() == '[' || trimmed.front() == '{')) {
          const EntityId npcEnt = op.sourceEntity.valid()
                                    ? op.sourceEntity
                                    : (!op.strB.empty() ? world.npcBySymbol(op.strB) : EntityId{});
          const EntityId heroEnt = op.entity.valid() ? op.entity : world.heroId();
          RpgStoryRuntime::ChapterAdvanceHook chAdv;
          if(storyHooks.advanceChapter)
            chAdv = storyHooks.advanceChapter;
          (void)RpgStoryRuntime::executeStepsIr(
            trimmed, &registry, state, world, heroEnt, npcEnt, ownerMod, chAdv);
          } else {
          world.callStoryIr(op.strA, op.sourceEntity, op.entity, op.intArgs);
          }
        break;
        }
      case OpKind::KillNpc:
        world.killNpc(op.entity);
        break;
      case OpKind::WaterOp:
        if(op.count >= waterOps.size() || !world.applyWaterOp(waterOps[op.count], registry, error))
          return false;
        appliedWater[op.count] = true;
        break;
      }
    }
  for(size_t i = 0; i < waterOps.size(); ++i) {
    if(!appliedWater[i] && !world.applyWaterOp(waterOps[i], registry, error))
      return false;
    }
  waterGuard.committed = true;
  return true;
  }

} // namespace modkit
