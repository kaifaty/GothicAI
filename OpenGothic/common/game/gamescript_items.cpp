#include "gamescript.h"

#include "basestore.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/basescripts.h"
#include "game/gamesession.h"
#include "game/healing.h"
#include "gothic.h"
#include "loadprobe.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "modkit/modcontent.h"
#include "modkit/rpg_herocontrols.h"
#include "resources.h"
#include "utils/string_frm.h"
#include "world/benchhooks.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include "settings.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

void GameScript::loadNativeDefinitions(const NativeBaseCatalog::Selection& catalog) {
  const auto& base = Resources::baseDir();
  const auto sha = catalog.profile->gameSha256;
  itemDefinitions = ItemDefinitionRuntime::loadNative(base,catalog,sha);
  routineDefinitions = RoutineDefinitionRuntime::load(base,catalog,sha);
  npcDefinitions = NpcDefinitionRuntime::load(base,catalog,sha);
  npcDefinitions.helpers = NpcHelperRuntime::load(base,catalog,sha);
  activityDefinitions = ActivityDefinitionRuntime::load(base,catalog,sha);
  const auto* callback = NativeBaseCatalog::findIdentity(catalog.npcCallbacks,"B_ASSESSQUIETSOUND");
  if(callback==nullptr)
    throw BaseStore::Error("missing native quiet sound callback");
  quietSound = {ScriptFn(callback->id),intConstant("PERC_DIST_HEIGHT").value(),intConstant("PERC_DIST_INDOOR_HEIGHT").value()};
  nativeRoutineProgram = true;
  }

int32_t GameScript::itemRuntimeInt(std::string_view name) const {
  const auto value=globalIntSymbol(name);
  if(!value)
    throw std::runtime_error("missing item runtime integer "+std::string(name));
  return *value;
  }

void GameScript::setItemRuntimeInt(std::string_view name, int32_t value) {
  if(!setGlobalIntSymbol(name,value))
    throw std::runtime_error("missing mutable item runtime integer "+std::string(name));
  }

std::optional<std::string_view> GameScript::tryItemRuntimeText(std::string_view name) const {
  if(const auto patched = patchedUiStringText(name))
    return *patched;
  if(const auto* field=std::get_if<ScriptVars::Array<std::string>>(runtimeState.find(name)))
    return field->values.front();
  if(const auto* constant=NativeBaseCatalog::findConstant(*baseNativeCatalog(),name))
    if(const auto* values=std::get_if<std::vector<std::string>>(&constant->values))
      return values->front();
  return std::nullopt;
  }

std::string_view GameScript::itemRuntimeText(std::string_view name) const {
  if(const auto value = tryItemRuntimeText(name))
    return *value;
  throw std::runtime_error("missing item runtime text "+std::string(name));
  }

void GameScript::setItemRuntimeText(std::string_view name, std::string_view value) {
  if(auto* field=std::get_if<ScriptVars::Array<std::string>>(runtimeState.find(name))) {
    field->values.front()=value;
    return;
    }
  throw std::runtime_error("missing mutable item runtime text "+std::string(name));
  }

auto GameScript::createItemForQuery(size_t instance) -> std::shared_ptr<ItemRecord> {
  auto item=std::make_shared<daedalus::IItem>();
  if(instance>UINT32_MAX)
    throw std::runtime_error("item archetype is out of range");
  const auto id=uint32_t(instance);
  if(id>=modkit::ContentRegistry::ModItemIdBase) {
    const auto* arch = owner.contentRegistry().findItemByRuntimeId(id);
    if(arch!=nullptr) {
      static_cast<ItemRecord&>(*item) = arch->record;
      item->setRecordIdentity(id);
      return item;
      }
    throw std::runtime_error("missing mod item archetype "+std::to_string(id));
    }
  if(id==itemDefinitions.brokenEye) {
    static_cast<ItemRecord&>(*item)=brokenEyePrepared;
    item->text[0]=itemRuntimeText("TEXT_INNOSEYE_SETTING");
    item->text[1]=itemRuntimeText("TEXT_INNOSEYE_GEM");
    } else {
    static_cast<ItemRecord&>(*item)=itemDefinitions.items.at(id);
    }
  item->setRecordIdentity(id);
  return item;
  }

void GameScript::registerStockItems(modkit::ContentRegistry& registry) const {
  const auto* catalog = baseNativeCatalog();
  if(catalog==nullptr)
    return;
  std::string regErr;
  for(const auto& ident : catalog->identities.items) {
    std::string canonical = "base_gothic:";
    canonical.reserve(canonical.size() + ident.name.size());
    for(char c : ident.name)
      canonical.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    if(const auto baseIt = baselineStockItems.find(ident.id); baseIt!=baselineStockItems.end()) {
      registry.registerStockItem(canonical, ident.id, baseIt->second, regErr);
      continue;
      }
    if(ident.id == itemDefinitions.brokenEye) {
      registry.registerStockItem(canonical, ident.id, brokenEyePrepared, regErr);
      continue;
      }
    if(const auto it = itemDefinitions.items.find(ident.id); it!=itemDefinitions.items.end())
      registry.registerStockItem(canonical, ident.id, it->second, regErr);
    }
  }

const ItemRecord* GameScript::itemRecordForQuery(size_t instance) const {
  if(instance<=UINT32_MAX) {
    const auto id = uint32_t(instance);
    if(id>=modkit::ContentRegistry::ModItemIdBase) {
      if(const auto* arch = owner.contentRegistry().findItemByRuntimeId(id))
        return &arch->record;
      return nullptr;
      }
    const auto definition = itemDefinitions.items.find(id);
    if(definition!=itemDefinitions.items.end())
      return &definition->second;
    if(itemDefinitions.brokenEye==instance)
      return &brokenEyePrepared;
    }
  return nullptr;
  }

std::optional<std::string> GameScript::itemNameForQuery(size_t instance) {
  if(const auto* record = itemRecordForQuery(instance))
    return record->name;
  return std::nullopt;
  }

std::optional<int32_t> GameScript::itemValueForQuery(size_t instance) const {
  if(const auto* record = itemRecordForQuery(instance))
    return record->value;
  return std::nullopt;
  }

bool GameScript::hasDirectorNpcVisual() const {
  const auto& calls=baseNativeCatalog()->npcConstructor.calls;
  const auto visual=calls.find("B_SETNPCVISUAL");
  return visual!=calls.end() && npcDefinitions.helpers.helpers.contains(visual->second.id);
  }

void GameScript::setupDirectorNpcEquipment(Npc& npc, const DirectorNpcLook* look,
                                          std::span<const std::pair<uint32_t,int32_t>> items) {
  struct RestoreSelf {
    ScriptVars::Object& slot;
    ScriptVars::Object previous;
    ~RestoreSelf() { slot=std::move(previous); }
    };
  const auto actor=std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  auto& slot=storyActorSlot("SELF");
  const RestoreSelf restore{slot,slot};
  slot=actor;

  if(look!=nullptr) {
    if(!hasDirectorNpcVisual()) {
      Tempest::Log::e("[story] ",storyNpcName(npc.instanceSymbol()),": no prepared visual helper");
      return;
      }
    // Remove the template's armor before dressing the new actor.
    if(auto* previous = npc.currentArmor()) {
      const auto instance = previous->clsId();
      npc.unequipItem(instance);
      npc.delItem(instance,1);
      }
    using Value=NpcHelperDefinitions::Value;
    const std::array arguments={
      Value{.kind=Value::Kind::Self},
      Value{.integer=look->gender},
      Value{.kind=Value::Kind::String,.text=look->head},
      Value{.integer=look->face},
      Value{.integer=look->skin},
      Value{.integer=look->armor},
      };
    const auto id=baseNativeCatalog()->npcConstructor.calls.at("B_SETNPCVISUAL").id;
    invokeNpcHelper(actor,id,arguments);
    }
  for(const auto& [item,count] : items)
    createinvitems(actor,int32_t(item),count);
  }

void GameScript::bindPreparedInventory() {
  bindRuntimeVariable("B_GIVEINVITEMS.AMOUNT",inventoryTransferVariables.amount);
  bindRuntimeVariable("B_GIVEINVITEMS.ITEMINSTANCE",inventoryTransferVariables.item);
  bindRuntimeVariable("B_GIVEINVITEMS.ITEMNAME",inventoryTransferVariables.itemName);
  bindRuntimeVariable("B_GIVEINVITEMS.CONCATTEXT",inventoryTransferVariables.notice);
  const auto* catalog=baseNativeCatalog();
  if(itemDefinitions.brokenEye) {
    ItemRecord eye{};
    eye.name=itemRuntimeText("ITEM_BROKEN_EYE_NAME");
    eye.main_flag=itemRuntimeInt("ITEM_KAT_MAGIC");
    eye.flags=ItemFlag::AMULET | ItemFlag::MISSION;
    eye.visual=itemRuntimeText("ITEM_BROKEN_EYE_VISUAL");
    eye.material=itemRuntimeInt("MAT_STONE");
    eye.description=eye.name;
    const auto* equip=NativeBaseCatalog::findIdentity(catalog->itemCallbacks,"EQUIP_ITMI_INNOSEYE_BROKEN_MIS");
    if(equip==nullptr)
      throw std::runtime_error("missing broken Eye of Innos equipment effect");
    eye.on_equip=int32_t(equip->id);
    eye.inv_zbias=itemRuntimeInt("INVCAM_ENTF_AMULETTE_STANDARD");
    brokenEyePrepared=std::move(eye);
    }
  inventoryTransferText = {
    findItemInstance("ITMI_GOLD").value(),
    itemRuntimeText("PRINT_GOLDGEGEBEN"),itemRuntimeText("PRINT_GOLDERHALTEN"),
    itemRuntimeText("PRINT_ADDON_GEGEBEN"),itemRuntimeText("PRINT_ADDON_ERHALTEN"),
    itemRuntimeText("PRINT_ITEMSGEGEBEN"),itemRuntimeText("PRINT_ITEMSERHALTEN"),
    itemRuntimeInt("YPOS_GOLDGIVEN"),itemRuntimeInt("YPOS_GOLDTAKEN"),
    itemRuntimeInt("YPOS_ITEMGIVEN"),itemRuntimeInt("YPOS_ITEMTAKEN")
    };
  inventoryTransferFont=itemRuntimeText("FONT_SCREENSMALL");

  }

bool GameScript::bindPreparedItem(const std::shared_ptr<daedalus::IItem>& item, uint32_t instance) {
  if(instance>=modkit::ContentRegistry::ModItemIdBase) {
    item->setRecordIdentity(instance);
    return true;
    }
  auto* alias=ownedInstance(instance);
  if(alias==nullptr || (!itemDefinitions.items.contains(instance) && itemDefinitions.brokenEye!=instance))
    throw std::runtime_error("missing prepared item archetype "+std::to_string(instance));
  item->setRecordIdentity(instance);
  *alias=item;
  return true;
  }

void GameScript::initializeInstanceItem(const std::shared_ptr<daedalus::IItem>& item, size_t instance) {
  LoadProbe::Vobs::Scope probe("script_item");
  LoadProbe::Startup::Scope itemProbe(LoadProbe::Startup::Script,false,"placed-items");
  if(instance>UINT32_MAX)
    throw std::runtime_error("item archetype is out of range");
  const auto id=uint32_t(instance);
  if(id>=modkit::ContentRegistry::ModItemIdBase) {
    const auto* arch = owner.contentRegistry().findItemByRuntimeId(id);
    if(arch==nullptr)
      throw std::runtime_error("missing mod item archetype "+std::to_string(id));
    static_cast<ItemRecord&>(*item) = arch->record;
    item->setRecordIdentity(id);
    return;
    }
  bindPreparedItem(item,id);
  if(itemDefinitions.brokenEye==id) {
    static_cast<ItemRecord&>(*item)=brokenEyePrepared;
    item->text[0]=itemRuntimeText("TEXT_INNOSEYE_SETTING");
    item->text[1]=itemRuntimeText("TEXT_INNOSEYE_GEM");
    } else {
    static_cast<ItemRecord&>(*item)=itemDefinitions.items.at(id);
    }
  }

bool GameScript::invokeStockItemProgram(uint32_t function) {
  if(!itemDefinitions.itemUsePrograms.contains(function))
    return false;

  if(const auto it=itemDefinitions.documents.find(function); it!=itemDefinitions.documents.end()) {
    using storygraph::NativeValue;
    const auto& document=it->second;
    auto* slot=runtimeState.find(document.handle);
    auto* handle=slot ? std::get_if<ScriptVars::Array<int32_t>>(slot) : nullptr;
    if(handle==nullptr || handle->values.size()!=1)
      throw std::runtime_error("missing runtime handle for an item document");

    const auto invoke=[&](std::string_view name,std::span<const NativeValue> arguments) {
      const auto action=nativeExternals.find(name);
      if(action==nativeExternals.end())
        throw std::runtime_error("missing engine action for an item document: "+std::string(name));
      return action->second.call(arguments,{},{});
      };
    const auto id=invoke(document.map ? "DOC_CREATEMAP" : "DOC_CREATE",{}).value.i;
    handle->values[0]=id;
    std::vector<NativeValue> arguments{NativeValue::integer(id)};
    for(const auto& call:document.calls) {
      arguments.resize(1);
      for(const auto& arg:call.arguments) {
        if(const auto* str=std::get_if<std::string>(&arg))
          arguments.push_back(NativeValue::str(*str));
        else
          arguments.push_back(NativeValue::integer(std::get<int32_t>(arg)));
        }
      invoke(call.function,arguments);
      }
    arguments.resize(1);
    invoke("DOC_SHOW",arguments);
    return true;
    }

  int32_t result=0;
  bool failed=false;
  const auto ran=invokeStockProgram(function,result,&failed);
  if(failed)
    throw std::runtime_error("prepared item effect failed "+std::to_string(function));
  return ran;
  }

std::optional<int32_t> GameScript::ScriptSymbolBridge::getInt(std::string_view symbol) const {
  if(const auto v = owner.globalIntSymbol(symbol))
    return v;
  if(const auto itemId = owner.findItemInstance(symbol))
    return int32_t(*itemId);
  if(const auto npcId = owner.storyNpcId(symbol))
    return int32_t(*npcId);
  if(const auto fnId = owner.storyScriptFunctionId(symbol))
    return int32_t(*fnId);
  return std::nullopt;
  }

bool GameScript::ScriptSymbolBridge::setInt(std::string_view symbol, int32_t value) {
  return owner.setGlobalIntSymbol(symbol, value);
  }

std::optional<std::string> GameScript::ScriptSymbolBridge::getText(std::string_view symbol) const {
  if(const auto text = owner.tryItemRuntimeText(symbol))
    return std::string(*text);
  return std::nullopt;
  }

GameScript::ActorScope::ActorScope(ScriptVars::Object& slot, Npc* actor)
  : slot(slot), previous(slot) {
  slot = actor != nullptr ? std::static_pointer_cast<daedalus::INpc>(actor->handlePtr()) : nullptr;
  }

bool GameScript::openModDocument(const modkit::DocumentOpenSpec& spec) {
  using storygraph::NativeValue;
  const auto invoke = [&](std::string_view name, std::span<const NativeValue> args) {
    const auto action = nativeExternals.find(name);
    if(action == nativeExternals.end())
      throw std::runtime_error("missing engine action for document: " + std::string(name));
    return action->second.call(args, {}, {});
    };
  const int32_t id = invoke(spec.isMap ? "DOC_CREATEMAP" : "DOC_CREATE", {}).value.i;
  setGlobalIntSymbol("NDOCID", id);
  const int32_t pageCount = int32_t(spec.pages.size());
  if(pageCount > 0) {
    const std::array args = {NativeValue::integer(id), NativeValue::integer(pageCount)};
    invoke("DOC_SETPAGES", args);
    }
  for(int32_t i = 0; i < pageCount; ++i) {
    const auto& page = spec.pages[size_t(i)];
    if(!page.texture.empty()) {
      const std::array args = {NativeValue::integer(id), NativeValue::integer(i), NativeValue::str(page.texture), NativeValue::integer(page.scale)};
      invoke("DOC_SETPAGE", args);
      }
    if(!page.font.empty()) {
      const std::array args = {NativeValue::integer(id), NativeValue::integer(i), NativeValue::str(page.font)};
      invoke("DOC_SETFONT", args);
      }
    if(page.margins[0] != 0 || page.margins[1] != 0 || page.margins[2] != 0 || page.margins[3] != 0) {
      const std::array args = {NativeValue::integer(id), NativeValue::integer(i), NativeValue::integer(page.margins[0]),
                               NativeValue::integer(page.margins[1]), NativeValue::integer(page.margins[2]),
                               NativeValue::integer(page.margins[3]), NativeValue::integer(1)};
      invoke("DOC_SETMARGINS", args);
      }
    for(const auto& line : page.lines) {
      const std::array args = {NativeValue::integer(id), NativeValue::integer(i), NativeValue::str(line)};
      invoke("DOC_PRINTLINE", args);
      }
    }
  if(spec.isMap) {
    if(!spec.level.empty()) {
      const std::array args = {NativeValue::integer(id), NativeValue::str(spec.level)};
      invoke("DOC_SETLEVEL", args);
      }
    const std::array args = {NativeValue::integer(id), NativeValue::integer(spec.levelCoords[0]),
                             NativeValue::integer(spec.levelCoords[1]), NativeValue::integer(spec.levelCoords[2]),
                             NativeValue::integer(spec.levelCoords[3])};
    invoke("DOC_SETLEVELCOORDS", args);
    }
  const std::array showArgs = {NativeValue::integer(id)};
  invoke("DOC_SHOW", showArgs);
  return true;
  }

modkit::RpgEffectEnv GameScript::makeEffectEnv(bool withDocumentSink) {
  modkit::RpgEffectEnv env;
  env.registry     = &owner.contentRegistry();
  env.modHost      = &owner.modHost();
  env.symbolBridge = &symbolBridge;
  if(withDocumentSink) {
    env.documentSink = [this](Npc&, const modkit::DocumentOpenSpec& spec) {
      return openModDocument(spec);
      };
    }
  return env;
  }

void GameScript::applyWispEquipmentEffect(bool equip) {
  const auto name = equip ? "EQUIP_WISPDETECTOR.DETWSP" : "UNEQUIP_WISPDETECTOR.DETWSP";
  const auto id = storyNpcId("WISP_DETECTOR").value();
  const auto no = itemRuntimeInt("FALSE");
  if(equip && itemRuntimeInt("EQUIP_WISPDETECTOR_ONETIME") == no) {
    const auto yes = itemRuntimeInt("TRUE");
    setItemRuntimeInt("PLAYER_TALENT_WISPDETECTOR", yes);
    setItemRuntimeInt("WISPSEARCHING", itemRuntimeInt("WISPSEARCH_NF"));
    setItemRuntimeInt("EQUIP_WISPDETECTOR_ONETIME", yes);
    }
  const auto wisp = hlp_getnpc(int32_t(id));
  storyActorSlot(name) = wisp;
  const bool hasLuaHook = equip
    ? owner.modHost().hasItemEquipHook("base_gothic:itam_addon_wispdetector")
    : owner.modHost().hasItemUnequipHook("base_gothic:itam_addon_wispdetector");
  if(equip) {
    ai_teleport(wisp, itemRuntimeText("ITEM_WISP_SPAWN_WAYPOINT"));
    const auto self = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("SELF"));
    wld_spawnnpcrange(self, int32_t(id), 1, 500.f);
    if(!hasLuaHook) {
      const auto spawned = hlp_getnpc(int32_t(id));
      wld_playeffect(itemRuntimeText("ITEM_WISP_VISUAL"), spawned, spawned, 0, 0, 0, no);
      snd_play(itemRuntimeText("ITEM_WISP_EQUIP_SOUND"));
      }
    } else {
    if(!hasLuaHook && !npc_isdead(wisp))
      snd_play(itemRuntimeText("ITEM_WISP_UNEQUIP_SOUND"));
    ai_teleport(wisp, itemRuntimeText("ITEM_WISP_REMOVE_WAYPOINT"));
    const auto [self, other] = storyActors();
    const auto localId = runtimeState.id(name).value();
    const auto removed = callStoryFunction("B_REMOVENPC", self, other, {int32_t(localId)});
    if(!removed.ok)
      throw std::runtime_error("cannot remove Wisp detector: " + removed.error);
    ai_teleport(wisp, itemRuntimeText("ITEM_WISP_RETURN_WAYPOINT"));
    }
  }

namespace {
std::string_view attributeKeyForIndex(Attribute attr) {
  switch(attr) {
    case ATR_HITPOINTS:    return "hp";
    case ATR_HITPOINTSMAX: return "hp_max";
    case ATR_MANA:         return "mana";
    case ATR_MANAMAX:      return "mana_max";
    case ATR_STRENGTH:     return "str";
    case ATR_DEXTERITY:    return "dex";
    default:               return {};
    }
  }

std::optional<Attribute> parsePermanentAttrKey(std::string_view stat) {
  if(stat == "hp_max")   return ATR_HITPOINTSMAX;
  if(stat == "mana_max") return ATR_MANAMAX;
  if(stat == "str")      return ATR_STRENGTH;
  if(stat == "dex")      return ATR_DEXTERITY;
  return std::nullopt;
  }

std::string_view protectionKeyForIndex(Protection prot) {
  switch(prot) {
    case PROT_BARRIER: return "barrier";
    case PROT_BLUNT:   return "blunt";
    case PROT_EDGE:    return "edge";
    case PROT_FIRE:    return "fire";
    case PROT_FLY:     return "fly";
    case PROT_MAGIC:   return "magic";
    case PROT_POINT:   return "point";
    case PROT_FALL:    return "fall";
    default:           return {};
    }
  }

std::optional<int32_t> talentIndexForKey(std::string_view stat) {
  if(stat == "1h")        return TALENT_1H;
  if(stat == "2h")        return TALENT_2H;
  if(stat == "bow")       return TALENT_BOW;
  if(stat == "crossbow")  return TALENT_CROSSBOW;
  return std::nullopt;
  }
} // namespace

const modkit::ItemArchetype* GameScript::fallbackStockItemArchetype(uint32_t runtimeId) {
  if(const auto it = fallbackItemArchetypes.find(runtimeId); it != fallbackItemArchetypes.end())
    return &it->second;

  const auto* catalog = baseNativeCatalog();
  const auto* rec = itemRecordForQuery(runtimeId);
  if(catalog == nullptr || rec == nullptr)
    return nullptr;

  modkit::ItemArchetype def;
  if(const auto* existing = owner.contentRegistry().findItemByRuntimeId(runtimeId))
    def = *existing;
  else {
    def.runtimeId = runtimeId;
    def.record    = *rec;
    def.ownerMod  = "base_gothic";
    if(const auto* ident = NativeBaseCatalog::findIdentity(catalog->identities.items, runtimeId)) {
      def.id = "base_gothic:";
      for(char c : ident->name)
        def.id.push_back(char(std::tolower(static_cast<unsigned char>(c))));
      }
    }

  const uint32_t useFn = uint32_t(rec->on_state[0]);
  if(useFn != 0) {
    if(const auto it = itemDefinitions.restoreEffects.find(useFn); it != itemDefinitions.restoreEffects.end()) {
      auto pushRestore = [&](const ItemDefinitionRuntime::RestoreChange& ch) {
        modkit::ItemUseEffectDef eff;
        eff.type   = "restore";
        eff.stat   = std::string(attributeKeyForIndex(ch.attribute));
        eff.amount = ch.amount;
        if(!eff.stat.empty())
          def.effects.useEffects.push_back(std::move(eff));
        };
      pushRestore(it->second.first);
      if(it->second.second)
        pushRestore(*it->second.second);
      }
    else if(const auto it = itemDefinitions.fullRestoreEffects.find(useFn); it != itemDefinitions.fullRestoreEffects.end()) {
      modkit::ItemUseEffectDef eff;
      eff.type = "full_restore";
      eff.stat = std::string(attributeKeyForIndex(it->second.attribute));
      if(!eff.stat.empty())
        def.effects.useEffects.push_back(std::move(eff));
      }
    else if(const auto it = itemDefinitions.permanentAttributeEffects.find(useFn); it != itemDefinitions.permanentAttributeEffects.end()) {
      modkit::ItemUseEffectDef eff;
      eff.type   = "permanent_attr";
      eff.stat   = std::string(attributeKeyForIndex(it->second.increase.attribute));
      eff.amount = it->second.increase.amount;
      if(it->second.refill)
        eff.refillStat = std::string(attributeKeyForIndex(*it->second.refill));
      if(!eff.stat.empty())
        def.effects.useEffects.push_back(std::move(eff));
      }
    }

  auto appendEquipFromCallback = [&](uint32_t cbId, bool isEquipSlot) {
    if(cbId == 0)
      return;
    auto& dst = isEquipSlot ? def.effects.equipEffects : def.effects.unequipEffects;
    if(const auto it = itemDefinitions.armorSetEffects.find(cbId); it != itemDefinitions.armorSetEffects.end()) {
      if(!def.effects.armorSet.has_value()) {
        modkit::ItemSetDef set;
        set.role      = "armor";
        set.armorFlag = std::string(storySymbolName(it->second.armorFlag));
        set.beltFlag  = std::string(storySymbolName(it->second.beltFlag));
        const int32_t bonus = itemRuntimeInt("BA_BONUS01");
        set.equipBonus = bonus;
        set.unequipBonus = bonus;
        def.effects.armorSet = std::move(set);
        }
      return;
      }
    if(const auto it = itemDefinitions.fightSkillEffects.find(cbId); it != itemDefinitions.fightSkillEffects.end()) {
      modkit::ItemEquipEffectDef eff;
      eff.type = "talent_delta";
      switch(it->second.talent) {
        case TALENT_1H:       eff.stat = "1h"; break;
        case TALENT_2H:       eff.stat = "2h"; break;
        case TALENT_BOW:      eff.stat = "bow"; break;
        case TALENT_CROSSBOW: eff.stat = "crossbow"; break;
        default: break;
        }
      eff.amount     = it->second.delta;
      eff.playerOnly = it->second.playerOnly;
      if(!eff.stat.empty())
        dst.push_back(std::move(eff));
      return;
      }
    if(const auto it = itemDefinitions.equipmentStatEffects.find(cbId); it != itemDefinitions.equipmentStatEffects.end()) {
      const int32_t sign = it->second.equip ? 1 : -1;
      for(const auto& ch : it->second.changes) {
        modkit::ItemEquipEffectDef eff;
        if(const auto* prot = std::get_if<Protection>(&ch.stat)) {
          eff.type = "protection_delta";
          eff.stat = std::string(protectionKeyForIndex(*prot));
          eff.amount = ch.amount * sign;
          }
        else if(const auto* write = std::get_if<ItemDefinitionRuntime::EquipmentAttributeWrite>(&ch.stat)) {
          eff.type = "stat_delta";
          eff.stat = std::string(attributeKeyForIndex(write->attribute));
          eff.amount = ch.amount * sign;
          eff.directWrite = true;
          eff.minValue = write->minimum;
          }
        else {
          eff.type = "stat_delta";
          eff.stat = std::string(attributeKeyForIndex(std::get<Attribute>(ch.stat)));
          eff.amount = ch.amount * sign;
          }
        if(!eff.stat.empty())
          dst.push_back(std::move(eff));
        }
      return;
      }
    const auto* cbIdent = NativeBaseCatalog::findIdentity(catalog->itemCallbacks, cbId);
    if(cbIdent == nullptr || (!cbIdent->name.starts_with("EQUIP_") && !cbIdent->name.starts_with("UNEQUIP_")))
      return;
    const bool fnEquip = cbIdent->name.starts_with("EQUIP_");
    const int32_t sign = fnEquip ? 1 : -1;
    const std::string_view itemTag = fnEquip ? std::string_view(cbIdent->name).substr(6)
                                             : std::string_view(cbIdent->name).substr(8);
    if(itemTag == "ITMI_INNOSEYE_BROKEN_MIS" && fnEquip) {
      modkit::ItemEquipEffectDef eff;
      eff.type = "script";
      eff.stat = "play_vfx:spellFX_Fear";
      dst.push_back(eff);
      eff.stat = "play_sound:MFX_FEAR_CAST";
      dst.push_back(eff);
      }
    else if(itemTag == "ZAUBERSTAB") {
      modkit::ItemEquipEffectDef manaMax;
      manaMax.type = "stat_delta"; manaMax.stat = "mana_max"; manaMax.amount = 20 * sign; manaMax.playerOnly = true;
      modkit::ItemEquipEffectDef manaCur;
      manaCur.type = "stat_delta"; manaCur.stat = "mana"; manaCur.amount = 20 * sign; manaCur.playerOnly = true; manaCur.minValue = 0;
      dst.push_back(std::move(manaMax));
      dst.push_back(std::move(manaCur));
      }
    else if(itemTag == "ORCELITERING") {
      modkit::ItemEquipEffectDef eff;
      eff.type = "stat_delta"; eff.stat = "str"; eff.amount = -20 * sign;
      dst.push_back(std::move(eff));
      }
    else if(itemTag == "INNOSEYE" || itemTag == "ITAM_AMULETTOFDEATH_MIS") {
      static constexpr std::pair<const char*, const char*> kEye[] = {
        {"edge","AM_EYEPROTEDGE"}, {"blunt","AM_EYEPROTEDGE"}, {"point","AM_EYEPROTPOINT"},
        {"fire","AM_EYEPROTFIRE"}, {"magic","AM_EYEPROTMAGE"},
        };
      for(const auto& [prot, sym] : kEye) {
        modkit::ItemEquipEffectDef eff;
        eff.type = "protection_delta"; eff.stat = prot;
        eff.amount = ((itemTag == "INNOSEYE") ? itemRuntimeInt(sym) : 30) * sign;
        dst.push_back(std::move(eff));
        }
      }
    else {
      if(def.effects.armorSet.has_value())
        return;
      static constexpr struct Belt {
        std::string_view item;
        const char* equipped;
        const char* armor;
        } kBelts[] = {
          {"ITBE_ADDON_LEATHER_01", "LEATHER01_EQUIPPED", "LEATHERARMOR_EQUIPPED"},
          {"ITBE_ADDON_SLD_01",     "SLD01_EQUIPPED",     "SLDARMOR_EQUIPPED"},
          {"ITBE_ADDON_NOV_01",     "NOV01_EQUIPPED",     "NOVARMOR_EQUIPPED"},
          {"ITBE_ADDON_MIL_01",     "MIL01_EQUIPPED",     "MILARMOR_EQUIPPED"},
          {"ITBE_ADDON_KDF_01",     "KDF01_EQUIPPED",     "KDFARMOR_EQUIPPED"},
          {"ITBE_ADDON_MC",         "MC_EQUIPPED",        "MCARMOR_EQUIPPED"},
          };
      for(const auto& b : kBelts) {
        if(itemTag != b.item)
          continue;
        modkit::ItemSetDef set;
        set.role = "belt";
        set.setId = (itemTag == "ITBE_ADDON_MC") ? "mc" : std::string(b.item);
        set.beltFlag = b.equipped;
        set.armorFlag = b.armor;
        set.applyBaseBeforePlayerCheck = (itemTag == "ITBE_ADDON_LEATHER_01");
        const int32_t beltBase = itemRuntimeInt("BELT_PROT_01");
        for(const char* prot : {"edge", "blunt", "point"})
          set.baseEffects.push_back(modkit::ItemEquipEffectDef{"protection_delta", prot, beltBase, false, false, std::nullopt, {}, 0});
        const int32_t b1 = itemRuntimeInt("BA_BONUS01");
        for(const char* prot : {"edge", "blunt", "point", "magic", "fire"})
          set.bonusEffects.push_back(modkit::ItemEquipEffectDef{"protection_delta", prot, b1, false, false, std::nullopt, {}, 0});
        def.effects.armorSet = std::move(set);
        return;
        }
      static constexpr struct SetSpec {
        std::array<std::string_view, 3> items;
        const char* prefix;
        const char* visual;
        const char* sound;
        const char* stat;
        } kSets[] = {
          {{"ITAM_ADDON_HEALTH", "ITRI_ADDON_HEALTH_01", "ITRI_ADDON_HEALTH_02"}, "HP",  "ITEM_HEALTH_SET_VISUAL",   "ITEM_HEALTH_SET_SOUND",   "hp_max"},
          {{"ITAM_ADDON_MANA",   "ITRI_ADDON_MANA_01",   "ITRI_ADDON_MANA_02"  }, "MA",  "ITEM_MANA_SET_VISUAL",     "ITEM_MANA_SET_SOUND",     "mana_max"},
          {{"ITAM_ADDON_STR",    "ITRI_ADDON_STR_01",    "ITRI_ADDON_STR_02"   }, "STR", "ITEM_STRENGTH_SET_VISUAL", "ITEM_STRENGTH_SET_SOUND", "edge_blunt"},
          };
      for(const auto& s : kSets) {
        const auto pos = std::ranges::find(s.items, itemTag);
        if(pos == s.items.end())
          continue;
        const std::string pfx(s.prefix);
        modkit::ItemSetDef set;
        set.role = "artifact_piece";
        set.setId = pfx;
        set.amuletFlag = pfx + "_AMULETT_EQUIPPED";
        set.ring1Flag  = pfx + "_RING_1_EQUIPPED";
        set.ring2Flag  = pfx + "_RING_2_EQUIPPED";
        const size_t idx = size_t(pos - s.items.begin());
        set.pieceRole  = idx == 0 ? "amulet" : (idx == 1 ? "ring_1" : "ring_2");
        set.pieceFlag  = idx == 0 ? set.amuletFlag : (idx == 1 ? set.ring1Flag : set.ring2Flag);
        set.onceEffectFlag = pfx + "_ARTEFAKT_EFFEKT";
        set.vfx = std::string(tryItemRuntimeText(s.visual).value_or(""));
        set.sfx = std::string(tryItemRuntimeText(s.sound).value_or(""));
        set.valueSymbol = "C_" + pfx + "_ARTEFAKTVALUE." + pfx + "_ARTEFAKT_VALUE";
        set.oldValueSymbol = std::string(cbIdent->name) + ".OLDVALUE";
        set.newValueSymbol = std::string(cbIdent->name) + ".NEWVALUE";
        set.bonusStat = s.stat;
        set.ringSoloBonus     = itemRuntimeInt(pfx + "_RING_SOLO_BONUS");
        set.ringDoubleBonus   = itemRuntimeInt(pfx + "_RING_DOUBLE_BONUS");
        set.amuletSoloBonus   = itemRuntimeInt(pfx + "_AMULETT_SOLO_BONUS");
        set.amuletSingleBonus = itemRuntimeInt(pfx + "_AMULETT_EINRING_BONUS");
        set.amuletSetBonus    = itemRuntimeInt(pfx + "_AMULETT_ARTEFAKT_BONUS");
        def.effects.armorSet = std::move(set);
        return;
        }
      }
    };
  if(rec->on_equip > 0)
    appendEquipFromCallback(uint32_t(rec->on_equip), true);
  if(rec->on_unequip > 0)
    appendEquipFromCallback(uint32_t(rec->on_unequip), false);

  auto [inserted, _] = fallbackItemArchetypes.emplace(runtimeId, std::move(def));
  return &inserted->second;
  }

const modkit::ItemArchetype* GameScript::resolveItemArchetype(uint32_t runtimeId) {
  const auto* regArch = owner.contentRegistry().findItemByRuntimeId(runtimeId);
  if(runtimeId >= modkit::ContentRegistry::ModItemIdBase)
    return regArch;
  if(regArch != nullptr) {
    if(!regArch->effects.empty())
      return regArch;
    for(const auto& rec : owner.contentRegistry().patchHistory()) {
      if(rec.domain == "items" && rec.targetId == regArch->id &&
         (rec.field.empty() || rec.field == "*" ||
          rec.field == "use_effects" || rec.field == "equip_effects" ||
          rec.field == "unequip_effects" || rec.field == "armor_set" ||
          rec.field == "document" || rec.field == "on_use_script" ||
          rec.field == "on_equip_script" || rec.field == "on_unequip_script"))
        return regArch;
      }
    }
  return fallbackStockItemArchetype(runtimeId);
  }

std::optional<uint32_t> GameScript::uniqueStockItemByUseFn(uint32_t fnId) const {
  if(fnId == 0)
    return std::nullopt;
  std::optional<uint32_t> found;
  for(const auto& [itemId, rec] : itemDefinitions.items) {
    if(uint32_t(rec.on_state[0]) != fnId)
      continue;
    if(found.has_value())
      return std::nullopt;
    found = itemId;
    }
  return found;
  }

void GameScript::applyArmorSetParity(const modkit::ItemArchetype& arch, modkit::ItemArchetype& effective, bool equip) const {
  if(!effective.effects.armorSet.has_value())
    return;
  auto& set = *effective.effects.armorSet;
  if(set.role == "armor" && set.bonusEffects.empty() && set.equipBonus == 0 && set.equipBonusSymbol.empty()) {
    const int32_t bonus = itemRuntimeInt("BA_BONUS01");
    set.equipBonus   = bonus;
    set.unequipBonus = bonus;
    }
  if(!equip && set.role == "belt" &&
     (arch.id == "base_gothic:itbe_addon_mc" || set.setId == "mc" || set.beltFlag == "MC_EQUIPPED")) {
    const int32_t b1 = itemRuntimeInt("BA_BONUS01");
    const int32_t b2 = itemRuntimeInt("BA_BONUS02");
    const bool asymmetricMc = (set.equipBonus > 0 && set.unequipBonus > 0 && set.equipBonus != set.unequipBonus);
    if(asymmetricMc) {
      set.equipBonus   = b1;
      set.unequipBonus = b2;
      } else {
      for(auto& eff : set.bonusEffects) {
        if(eff.stat == "magic" || eff.stat == "fire")
          eff.amount = b2;
        }
      }
    }
  }

bool GameScript::applyTalentEquipParity(Npc& npc, modkit::ItemArchetype& effective, bool equip) {
  const auto addSkillId = storyScriptFunctionId("B_ADDFIGHTSKILL");
  if(!addSkillId.has_value())
    return false;
  bool applied = false;
  auto& list = equip ? effective.effects.equipEffects : effective.effects.unequipEffects;
  for(auto it = list.begin(); it != list.end();) {
    if(it->type != "talent_delta") {
      ++it;
      continue;
      }
    const auto talent = talentIndexForKey(it->stat);
    if(!talent.has_value()) {
      ++it;
      continue;
      }
    if(!it->playerOnly || npc.isPlayer()) {
      using Value = NpcHelperDefinitions::Value;
      const std::array arguments = {Value{.kind = Value::Kind::Self}, Value{.integer = *talent}, Value{.integer = it->amount}};
      invokeNpcHelper(std::static_pointer_cast<daedalus::INpc>(npc.handlePtr()), *addSkillId, arguments);
      }
    applied = true;
    it = list.erase(it);
    }
  return applied;
  }

namespace {
bool hasPatchedItemUseEffects(const modkit::ContentRegistry& registry, std::string_view itemId) {
  for(const auto& rec : registry.patchHistory()) {
    if(rec.domain != "items" || rec.targetId != itemId || rec.op == "disable" || rec.op == "remove")
      continue;
    if(rec.field.empty() || rec.field == "*" || rec.field == "use_effects" ||
       rec.field.starts_with("use_effects.") || rec.field.starts_with("use_effects[") ||
       rec.field == "on_use_script")
      return true;
    }
  return false;
  }
} // namespace

bool GameScript::executeItemUseEffects(Npc& npc, Item& it, const modkit::ItemArchetype& arch) {
  ActorScope self(storyActorSlot("SELF"), &npc);
  modkit::ItemArchetype rest = arch;
  bool executed = false;

  const bool externalHook    = owner.modHost().hasExternalItemUseEffectHook(arch.id);
  const bool patchedUse      = hasPatchedItemUseEffects(owner.contentRegistry(), arch.id);
  const bool suppressBaseLua = patchedUse && !externalHook;
  if(suppressBaseLua)
    rest.effects.onUseScript.clear();

  const auto raiseId = storyScriptFunctionId("B_RAISEATTRIBUTE");
  if(raiseId.has_value() && rest.effects.onUseScript.empty() &&
     (suppressBaseLua || !owner.modHost().hasItemUseEffectHook(arch.id))) {
    const auto actor = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
    const auto [_, other] = storyActors();
    for(auto effIt = rest.effects.useEffects.begin(); effIt != rest.effects.useEffects.end();) {
      if(effIt->type != "permanent_attr") {
        ++effIt;
        continue;
        }
      const auto attr = parsePermanentAttrKey(effIt->stat);
      if(!attr.has_value()) {
        ++effIt;
        continue;
        }
      const auto raise = callStoryFunction("B_RAISEATTRIBUTE", &npc, other, {&npc, int32_t(*attr), effIt->amount});
      if(!raise.ok)
        throw std::runtime_error("cannot raise item attribute: " + raise.error);
      if(effIt->refillStat == "hp")
        npc_changeattribute(actor, ATR_HITPOINTS, effIt->amount);
      else if(effIt->refillStat == "mana")
        npc_changeattribute(actor, ATR_MANA, effIt->amount);
      executed = true;
      effIt = rest.effects.useEffects.erase(effIt);
      }
    }

  if(!rest.effects.empty() || (!suppressBaseLua && owner.modHost().hasItemUseEffectHook(rest.id))) {
    auto env = makeEffectEnv();
    if(suppressBaseLua)
      env.modHost = nullptr;
    if(itemEffectRuntime.executeUse(npc, it, rest, env))
      executed = true;
    }
  return executed;
  }

void GameScript::onUseItem(Npc& npc, Item& it) {
  const uint32_t onState0 = uint32_t(it.handle().on_state[0]);
  if(handledUseInvoke.first == &npc && onState0 != 0 && handledUseInvoke.second == onState0) {
    handledUseInvoke = {nullptr, 0};
    return;
    }
  handledUseInvoke = {nullptr, 0};

  const uint32_t runtimeId = uint32_t(it.clsId());
  const auto* arch = resolveItemArchetype(runtimeId);
  if(arch == nullptr)
    return;

  if(onState0 != 0 && itemDefinitions.documents.contains(onState0) &&
     !patchedItemRuntimeIds.contains(runtimeId) &&
     arch->effects.onUseScript.empty() &&
     !owner.modHost().hasItemUseEffectHook(arch->id) &&
     arch->effects.useEffects.empty()) {
    ActorScope self(storyActorSlot("SELF"), &npc);
    invokeStockItemProgram(onState0);
    return;
    }

  executeItemUseEffects(npc, it, *arch);
  }

void GameScript::onEquipItem(Npc& npc, Item& it, bool equip) {
  ActorScope self(storyActorSlot("SELF"), &npc);
  const uint32_t runtimeId = uint32_t(it.clsId());
  const auto* arch = resolveItemArchetype(runtimeId);
  if(arch == nullptr)
    return;

  const auto* catalog = baseNativeCatalog();
  const auto* wispCb  = catalog ? NativeBaseCatalog::findIdentity(catalog->itemCallbacks, "EQUIP_WISPDETECTOR") : nullptr;
  const bool  isWisp  = (wispCb != nullptr && uint32_t(it.handle().on_equip) == wispCb->id) ||
                        arch->id == "base_gothic:itam_addon_wispdetector";
  if(isWisp)
    applyWispEquipmentEffect(equip);

  const bool isRanger = arch->id == "base_gothic:itri_ranger_addon" ||
                        arch->id == "base_gothic:itri_ranger_lares_addon" ||
                        arch->id == "base_gothic:itri_lancering";
  if(isRanger && !(equip ? owner.modHost().hasItemEquipHook(arch->id)
                         : owner.modHost().hasItemUnequipHook(arch->id))) {
    const auto actor = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
    const auto hero  = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
    if(hlp_getinstanceid(actor) == hlp_getinstanceid(hero)) {
      const auto yes = itemRuntimeInt("TRUE"), no = itemRuntimeInt("FALSE");
      if(equip) {
        if(itemRuntimeInt("ENTERED_ADDONWORLD") == no &&
           npc_hasitems(hero, int32_t(findItemInstance("ITRI_RANGER_ADDON").value())) == no)
          setItemRuntimeInt("RANGERRINGISLARESRING", yes);
        setItemRuntimeInt("SCISWEARINGRANGERRING", yes);
        Gothic::inst().onPrint(itemRuntimeText("PRINT_ADDON_SCISWEARINGRANGERRING"));
        } else {
        if(itemRuntimeInt("SC_ISRANGER") == no)
          setItemRuntimeInt("SCISWEARINGRANGERRING", no);
        setItemRuntimeInt("RANGERRINGISLARESRING", no);
        }
      }
    return;
    }

  modkit::ItemArchetype effective = *arch;
  applyArmorSetParity(*arch, effective, equip);
  (void)applyTalentEquipParity(npc, effective, equip);
  itemEffectRuntime.executeEquipChange(npc, it, effective, equip, makeEffectEnv(false));
  }

// --- Thin G2 hero-control wrappers delegating shared logic to modkit::RpgHeroControls ---

namespace {
struct G2PotionKeySpec {
  std::array<const char*,3> items;
  std::array<const char*,3> amounts;
  Attribute attribute;
  Attribute maximum;
  const char* emptyMessage;
  const char* fullMessage;
  };
constexpr G2PotionKeySpec kHealthKey = {
  {"ITPO_HEALTH_01","ITPO_HEALTH_02","ITPO_HEALTH_03"},
  {"HP_ESSENZ","HP_EXTRAKT","HP_ELIXIER"},
  ATR_HITPOINTS, ATR_HITPOINTSMAX, "HERO_HEALTH_POTION_MISSING", "HERO_HEALTH_POTION_FULL"
  };
constexpr G2PotionKeySpec kManaKey = {
  {"ITPO_MANA_01","ITPO_MANA_02","ITPO_MANA_03"},
  {"MANA_ESSENZ","MANA_EXTRAKT","MANA_ELIXIER"},
  ATR_MANA, ATR_MANAMAX, "HERO_MANA_POTION_MISSING", "HERO_MANA_POTION_FULL"
  };
int32_t subWrap(int32_t a, int32_t b) { return std::bit_cast<int32_t>(uint32_t(a) - uint32_t(b)); }
} // namespace

void GameScript::runStockHeroFeedback(std::string_view message, std::string_view line, bool gesture) {
  Gothic::inst().onPrint(itemRuntimeText(message));
  if(gesture || !line.empty()) {
    const auto self = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("SELF"));
    if(gesture)
      ai_playani(self,"T_DONTKNOW");
    if(!line.empty())
      sayToNpc(self,self,line,true);
    }
  }

void GameScript::runStockHeroMissingLockpick() {
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  if(npc_gettalentskill(hero,itemRuntimeInt("NPC_TALENT_PICKLOCK"))==itemRuntimeInt("FALSE"))
    runStockHeroFeedback("PRINT_NOPICKLOCKTALENT","$NOPICKLOCKTALENT",true);
  else
    runStockHeroFeedback("PRINT_PICKLOCKMISSING","$PICKLOCKMISSING",true);
  }

void GameScript::runStockHeroEmptyLoot() {
  const auto roll = hlp_random(100);
  setItemRuntimeInt("PLAYER_PLUNDER_IS_EMPTY.RND",roll);
  const auto keys = modkit::RpgHeroControls::selectEmptyLootKeys(roll, activeRules());
  std::string svm("$");
  svm.append(keys.svmKey);
  runStockHeroFeedback(keys.messageKey, svm);
  }

void GameScript::runStockHeroWeaponPenalty() {
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  const auto hp   = hero->attribute[ATR_HITPOINTS];
  const auto& penalty = activeRules().crime.beliarPenalty;
  const auto res  = modkit::RpgHeroControls::computeBeliarPenalty(hp, activeRules());
  setItemRuntimeInt("B_BLITZINARSCH.CURRENTHITPOINTS", hp);
  setItemRuntimeInt("B_BLITZINARSCH.BLITZINARSCH_HITPOINTS", res.nextHp);
  setItemRuntimeInt("B_BLITZINARSCH.ABZUG", res.lostHp);
  if(res.lostHp <= 0)
    return;
  std::string suffix(itemRuntimeText("HERO_WEAPON_DAMAGE_SUFFIX"));
  suffix += itemRuntimeText("NAME_DAMAGE");
  setItemRuntimeText("B_BLITZINARSCH.CONCATTEXT1", suffix);
  const std::string message = std::to_string(res.lostHp) + suffix;
  setItemRuntimeText("B_BLITZINARSCH.CONCATTEXT2", message);
  ai_printscreen(message, -1, itemRuntimeInt("YPOS_GOLDTAKEN"), itemRuntimeText("FONT_SCREENSMALL"), 2);
  wld_playeffect(penalty.vfx.empty() ? std::string_view("spellFX_BELIARSRAGE") : std::string_view(penalty.vfx),
                 hero, hero, 0, 0, 0, itemRuntimeInt("FALSE"));
  hero->attribute[ATR_HITPOINTS] = res.nextHp;
  }

void GameScript::runStockHeroEquipDenial(bool player, int32_t attribute, int32_t required) {
  setItemRuntimeInt("G_CANNOTUSE.BISPLAYER", player);
  setItemRuntimeInt("G_CANNOTUSE.NATTRIBUTE", attribute);
  setItemRuntimeInt("G_CANNOTUSE.NVALUE", required);
  if(attribute == ATR_MANAMAX && required == 666666) {
    setItemRuntimeText("G_CANNOTUSE.STRMESSAGE", itemRuntimeText("PRINT_ADDON_BELIARSCOURSE_MISSING"));
    runStockHeroWeaponPenalty();
    setItemRuntimeInt("SC_FAILEDTOEQUIPBELIARSWEAPON", itemRuntimeInt("TRUE"));
    } else {
    static constexpr std::string_view captions[] = {
      "PRINT_HITPOINTS_MISSING", "PRINT_HITPOINTS_MAX_MISSING", "PRINT_MANA_MISSING",
      "PRINT_MANA_MAX_MISSING", "PRINT_STRENGTH_MISSING", "PRINT_DEXTERITY_MISSING",
      };
    int32_t current = 0;
    auto reason = itemRuntimeText("HERO_EQUIP_UNKNOWN_REASON");
    if(attribute >= 0 && size_t(attribute) < std::size(captions)) {
      if(const auto self = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("SELF")))
        current = self->attribute[attribute];
      reason = itemRuntimeText(captions[attribute]);
      }
    const auto missing = subWrap(required, current);
    const auto number  = std::to_string(missing);
    std::string message = number;
    message += itemRuntimeText("HERO_EQUIP_ATTRIBUTE_SUFFIX");
    message += reason;
    setItemRuntimeText("G_CANNOTUSE.STRATTRIBUTEMISSING", reason);
    setItemRuntimeInt("G_CANNOTUSE.NATTRIBUTEVALUE", current);
    setItemRuntimeInt("G_CANNOTUSE.NDIFFERENCE", missing);
    setItemRuntimeText("G_CANNOTUSE.STRDIFFERENCE", number);
    setItemRuntimeText("G_CANNOTUSE.STRMESSAGE", message);
    }
  if(player)
    Gothic::inst().onPrint(itemRuntimeText("G_CANNOTUSE.STRMESSAGE"));
  }

void GameScript::runStockHeroCastDenial(bool player, int32_t requiredCircle, int32_t actualCircle) {
  const auto missing = subWrap(requiredCircle, actualCircle);
  const auto number  = std::to_string(missing);
  std::string message = number;
  message += itemRuntimeText("HERO_CAST_CIRCLE_SUFFIX");
  message += itemRuntimeText("PRINT_MAGCIRCLES_MISSING");
  setItemRuntimeInt("G_CANNOTCAST.BISPLAYER", player);
  setItemRuntimeInt("G_CANNOTCAST.NCIRCLENEEDED", requiredCircle);
  setItemRuntimeInt("G_CANNOTCAST.NCIRCLEPOSSESSED", actualCircle);
  setItemRuntimeInt("G_CANNOTCAST.NDIFFERENCE", missing);
  setItemRuntimeText("G_CANNOTCAST.STRDIFFERENCE", number);
  setItemRuntimeText("G_CANNOTCAST.STRMESSAGE", message);
  if(player)
    Gothic::inst().onPrint(message);
  }

int GameScript::playerHotKeyScreenMap(Npc& pl) {
  ActorScope self(storyActorSlot("SELF"), &pl);
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  constexpr auto saved = "PLAYERMAPINSTANCE", oldInstance = "PLAYER_HOTKEY_SCREEN_MAP.OLDINSTANCE",
                 newInstance = "PLAYER_HOTKEY_SCREEN_MAP.NEWINSTANCE";
  int32_t old = itemRuntimeInt(saved);
  setItemRuntimeInt(oldInstance, old);
  const auto saveMap = [&](int32_t item) {
    setItemRuntimeInt("B_SETPLAYERMAP.MAPINSTANCE", item);
    setItemRuntimeInt(saved, item);
    };
  if(npc_hasitems(hero, old) < 1 && old > 0) {
    old = 0;
    setItemRuntimeInt(oldInstance, old);
    saveMap(old);
    }
  setItemRuntimeInt(newInstance, old);
  const auto& registry = owner.contentRegistry();
  int32_t map = old;
  if(!registry.mapPresetItems().empty()) {
    if(old > 0) {
      if(const auto* arch = registry.findItemByRuntimeId(uint32_t(old));
         arch != nullptr && arch->effects.mapPreset.has_value() && !arch->effects.mapPreset->worldId.empty() &&
         !modkit::RpgHeroControls::containsCi(pl.world().name(), arch->effects.mapPreset->worldId))
        setItemRuntimeInt(newInstance, 0);
      }
    if(itemRuntimeInt(newInstance) <= 0) {
      const int32_t chosen = modkit::ItemEffectRuntime::openMap(
        pl, registry, [&](Npc&, const modkit::ItemArchetype& arch) {
          setItemRuntimeInt(newInstance, int32_t(arch.runtimeId));
          saveMap(int32_t(arch.runtimeId));
          return int32_t(arch.runtimeId);
          });
      map = chosen > 0 ? chosen : old;
      } else {
      map = itemRuntimeInt(newInstance);
      if(map > 0)
        saveMap(map);
      }
    } else {
    static constexpr const char* maps[] = {
      "ITWR_MAP_NEWWORLD","ITWR_MAP_SHRINE_MIS","ITWR_MAP_CAVES_MIS","ITWR_MAP_NEWWORLD_ORNAMENTS_ADDON",
      "ITWR_MAP_NEWWORLD_DEXTER","ITWR_SHATTEREDGOLEM_MIS","ITWR_MAP_ORCELITE_MIS","ITWR_MAP_NEWWORLD_CITY",
      "ITWR_MAP_OLDWORLD","ITWR_MAP_OLDWORLD_OREMINES_MIS","ITWR_MAP_ADDONWORLD","ITWR_ADDON_TREASUREMAP",
      };
    std::array<int32_t, std::size(maps)> ids;
    std::transform(std::begin(maps), std::end(maps), ids.begin(),
                   [&](const char* n) { return int32_t(findItemInstance(n).value()); });
    const std::span<const int32_t> all(ids);
    const auto khorinis   = all.first<8>();
    const auto valley     = all.subspan<8,2>();
    const auto jharkendar = all.last<2>();
    const int32_t level = itemRuntimeInt("CURRENTLEVEL");
    const auto filter = [&](std::span<const int32_t> g, const char* n) {
      if(level != itemRuntimeInt(n) && std::ranges::find(g, old) != g.end())
        setItemRuntimeInt(newInstance, 0);
      };
    filter(khorinis,"NEWWORLD_ZEN"); filter(valley,"OLDWORLD_ZEN"); filter(jharkendar,"ADDONWORLD_ZEN");
    const auto firstOwned = [&](std::span<const int32_t> g) -> int32_t {
      const auto it = std::ranges::find_if(g, [&](int32_t id) { return npc_hasitems(hero, id) >= 1; });
      return it == g.end() ? 0 : *it;
      };
    if(itemRuntimeInt(newInstance) <= 0) {
      std::span<const int32_t> g;
      if(level == itemRuntimeInt("NEWWORLD_ZEN")) g = khorinis;
      else if(level == itemRuntimeInt("OLDWORLD_ZEN")) g = valley;
      else if(level == itemRuntimeInt("ADDONWORLD_ZEN")) g = jharkendar;
      setItemRuntimeInt(newInstance, firstOwned(g));
      }
    if(old <= 0 && itemRuntimeInt(newInstance) <= 0)
      setItemRuntimeInt(newInstance, firstOwned(all));
    if(const int32_t sel = itemRuntimeInt(newInstance); sel > 0) {
      saveMap(sel);
      map = sel;
      }
    }
  if(map >= 0)
    pl.useItem(size_t(map));
  return map;
  }

bool GameScript::useInstantHotkeyPotion(Npc& pl, bool mana, std::string_view emptyMsg, std::string_view fullMsg) {
  return modkit::RpgHeroControls::useInstantHotkeyPotion(
    pl, mana, owner.contentRegistry(), itemEffectRuntime, makeEffectEnv(),
    itemRuntimeText(emptyMsg), itemRuntimeText(fullMsg),
    [](std::string_view msg) { Gothic::inst().onPrint(msg); },
    [this](std::string_view sfx) { snd_play(sfx); },
    [this](Npc& p, Item& it, const modkit::ItemArchetype& arch) { return executeItemUseEffects(p, it, arch); });
  }

void GameScript::playerHotLamePotion(Npc& pl) {
  if(Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  if(Settings::physicsFlags().meleeHealInterrupt && startHotkeyPotion(pl, true))
    return;
  if(pl.isDown())
    return;
  const int32_t missing = subWrap(pl.attribute(ATR_MANAMAX), pl.attribute(ATR_MANA));
  if(Settings::physicsFlags().meleeHealInterrupt) {
    if(!owner.contentRegistry().hotkeyItems("mana").empty()) {
      Gothic::inst().onPrint(itemRuntimeText(missing <= 0 ? kManaKey.fullMessage : kManaKey.emptyMessage));
      return;
      }
    } else if(useInstantHotkeyPotion(pl, true, kManaKey.emptyMessage, kManaKey.fullMessage)) {
    return;
    }
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  for(size_t i = kManaKey.items.size(); i > 0; --i) {
    const auto id = int32_t(findItemInstance(kManaKey.items[i - 1]).value());
    if(npc_hasitems(hero, id) > 0 && missing >= itemRuntimeInt(kManaKey.amounts[i - 1])) {
      pl.useItem(size_t(id), Item::NSLOT, false); snd_play("DRINKBOTTLE"); return;
      }
    }
  if(missing != 0) {
    for(const char* name : kManaKey.items) {
      const auto id = int32_t(findItemInstance(name).value());
      if(npc_hasitems(hero, id) > 0) {
        pl.useItem(size_t(id), Item::NSLOT, false); snd_play("DRINKBOTTLE"); return;
        }
      }
    }
  Gothic::inst().onPrint(itemRuntimeText(missing != 0 ? kManaKey.emptyMessage : kManaKey.fullMessage));
  }

void GameScript::playerHotLameHeal(Npc& pl) {
  if(Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  if(Settings::physicsFlags().meleeHealInterrupt && startHotkeyPotion(pl, false))
    return;
  if(pl.isDown())
    return;
  const int32_t missing = subWrap(pl.attribute(ATR_HITPOINTSMAX), pl.attribute(ATR_HITPOINTS));
  if(Settings::physicsFlags().meleeHealInterrupt) {
    if(!owner.contentRegistry().hotkeyItems("hp").empty()) {
      Gothic::inst().onPrint(itemRuntimeText(missing <= 0 ? kHealthKey.fullMessage : kHealthKey.emptyMessage));
      return;
      }
    } else if(useInstantHotkeyPotion(pl, false, kHealthKey.emptyMessage, kHealthKey.fullMessage)) {
    return;
    }
  const auto hero = std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot("HERO"));
  for(size_t i = kHealthKey.items.size(); i > 0; --i) {
    const auto id = int32_t(findItemInstance(kHealthKey.items[i - 1]).value());
    if(npc_hasitems(hero, id) > 0 && missing >= itemRuntimeInt(kHealthKey.amounts[i - 1])) {
      pl.useItem(size_t(id), Item::NSLOT, false); snd_play("DRINKBOTTLE"); return;
      }
    }
  if(missing != 0) {
    for(const char* name : kHealthKey.items) {
      const auto id = int32_t(findItemInstance(name).value());
      if(npc_hasitems(hero, id) > 0) {
        pl.useItem(size_t(id), Item::NSLOT, false); snd_play("DRINKBOTTLE"); return;
        }
      }
    }
  Gothic::inst().onPrint(itemRuntimeText(missing != 0 ? kHealthKey.emptyMessage : kHealthKey.fullMessage));
  }

bool GameScript::startHotkeyPotion(Npc& pl, bool mana) {
  const char* kind = mana ? "mana" : "health";
  auto note = [kind](std::string_view item) {
    if(Bench::isActive())
      Bench::note(string_frm("heal hotkey ", kind, ": ", item).c_str());
    };
  const auto& registry = owner.contentRegistry();
  if(!registry.hotkeyItems(mana ? "mana" : "hp").empty())
    return modkit::RpgHeroControls::startAnimatedHotkeyPotion(pl, mana, registry, note);
  if(pl.isDown()) { note("none"); return true; }
  if(pl.hasState(BS_ITEMINTERACT) || pl.hasQueuedItemUse()) return true;
  const auto& potion = mana ? kManaKey : kHealthKey;
  const auto missing = pl.attribute(potion.maximum) - pl.attribute(potion.attribute);
  Healing::Potion candidates[3] = {};
  for(size_t i = 0; i < potion.items.size(); ++i) {
    const auto id = findItemInstance(potion.items[i]);
    if(!id)
      throw std::runtime_error("missing potion hotkey item " + std::string(potion.items[i]));
    candidates[i] = {*id, itemRuntimeInt(potion.amounts[i]), pl.itemCount(*id) > 0};
    }
  const size_t selected = Healing::choosePotion(candidates, missing);
  if(selected == Healing::NoPotion) { note("none"); return false; }
  const auto itemName = storyItemName(uint32_t(selected));
  note(itemName);
  if(pl.weaponState() != WeaponState::NoWeapon && pl.itemUseInHandAnimation(*pl.getItem(selected)).empty()) {
    pl.stopAnim("");
    pl.aiPush(AiQueue::aiRemoveWeapon());
    }
  pl.aiPush(AiQueue::aiUseItem(int32_t(selected)));
  return true;
  }
