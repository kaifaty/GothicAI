#include "gamescript.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <optional>
#include <span>

#include <Tempest/Log>

#include "basestore.h"
#include "game/definitions/basescripts.h"
#include "game/definitions/dialoginfodata.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "loadprobe.h"
#include "modkit/contentregistry.h"
#include "resources.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <utility>

namespace {

int32_t fixedTalentLearnCost(int32_t talent, int32_t skill) {
  // Tables indexed by the verified NotR skill IDs.
  static constexpr uint8_t smith[] = {2,4,4,6,6,8,8,10,10,4,6,8,10};
  static constexpr uint8_t alchemy[] = {1,3,5,1,3,5,5,20,20,10,10,20,0,8,8};
  static constexpr uint8_t trophies[] = {3,3,5,3,3,1,1,1,1,3,1,3,3,3};
  static constexpr uint8_t languages[] = {5,10,15};
  static constexpr uint8_t wisp[] = {0,1,2,3,4,5,5};
  static constexpr uint8_t runes[] = {
     1, 3, 3, 5, 5,10,10, 5, 5, 5, //  0–9
     5, 5, 5, 5, 5, 5, 5, 5, 1, 5, // 10–19
     5, 3, 3,10, 3, 5, 5, 5, 5, 5, // 20–29
    10,10, 5,10,10,15,10,10,15,20, // 30–39
    20,10,20,20,20,20,20, 5, 5, 5, // 40–49
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 50–59
    15, 5, 5, 5, 5, 5, 5, 5, 5, 5, // 60–69
     5, 5,10, 5, 5,10              // 70–75
    };
  const auto price = [index=size_t(skill)](std::span<const uint8_t> table, int32_t fallback = 0) {
    return index<table.size() ? table[index] : fallback;
    };
  switch(talent) {
    case TALENT_MAGE:             return 1<=skill && skill<=6 ? 5 : 0;
    case TALENT_ACROBAT:
    case TALENT_SNEAK:            return 5;
    case TALENT_PICKPOCKET:
    case TALENT_PICKLOCK:         return 10;
    case TALENT_SMITH:            return price(smith);
    case TALENT_ALCHEMY:          return price(alchemy);
    case TALENT_TAKEANIMALTROPHY: return price(trophies);
    case TALENT_FOREIGNLANGUAGE:  return price(languages);
    case TALENT_WISPDETECTOR:     return price(wisp);
    case TALENT_RUNES:            return price(runes,5);
    default:                      return 0;
    }
  }

void applyModNpcVisual(Npc& actor, const modkit::NpcArchetypeDef& arch) {
  const std::string& visSource = !arch.model.empty() ? arch.model : arch.skeleton;
  if(visSource.empty())
    return;
  std::string vis = visSource;
  std::string ext;
  if(vis.size() > 4) {
    ext = vis.substr(vis.size() - 4);
    for(auto& c : ext)
      c = char(std::tolower(static_cast<unsigned char>(c)));
    }
  if(ext == ".glb") {
    for(auto& c : vis)
      c = char(std::toupper(static_cast<unsigned char>(c)));
    if(Resources::isSkinnedGltfVisual(vis)) {
      actor.setVisual(vis);
      actor.setVisualBody(0, 0, 0, 0, vis, "");
      actor.setAnim(Npc::Anim::Idle);
      } else {
      vis = vis.substr(0, vis.size() - 4) + ".3DS";
      actor.setVisualBody(0, 0, 0, 0, vis, "");
      }
    } else if(ext == ".3ds" || ext == ".mrm") {
    actor.setVisualBody(0, 0, 0, 0, vis, "");
    } else {
    actor.setVisual(vis);
    }
  }

void applyNpcAttrKey(NpcRecord& rec, std::string_view key, int32_t value) noexcept {
  if(key == "hp" || key == "hitpoints")
    rec.attribute[ATR_HITPOINTS] = value;
  else if(key == "hp_max" || key == "hitpoints_max")
    rec.attribute[ATR_HITPOINTSMAX] = value;
  else if(key == "mana")
    rec.attribute[ATR_MANA] = value;
  else if(key == "mana_max")
    rec.attribute[ATR_MANAMAX] = value;
  else if(key == "str" || key == "strength")
    rec.attribute[ATR_STRENGTH] = value;
  else if(key == "dex" || key == "dexterity")
    rec.attribute[ATR_DEXTERITY] = value;
  else if(key == "regen_hp" || key == "regenerate_hp")
    rec.attribute[ATR_REGENERATEHP] = value;
  else if(key == "regen_mana" || key == "regenerate_mana")
    rec.attribute[ATR_REGENERATEMANA] = value;
  }

void applyNpcProtKey(NpcRecord& rec, std::string_view key, int32_t value) noexcept {
  if(key == "edge")
    rec.protection[PROT_EDGE] = value;
  else if(key == "blunt")
    rec.protection[PROT_BLUNT] = value;
  else if(key == "point")
    rec.protection[PROT_POINT] = value;
  else if(key == "fire")
    rec.protection[PROT_FIRE] = value;
  else if(key == "magic")
    rec.protection[PROT_MAGIC] = value;
  else if(key == "fall")
    rec.protection[PROT_FALL] = value;
  }

} // namespace

auto GameScript::createNpc(Npc& owner, size_t instance, std::string_view waypoint, uint32_t& kind) -> std::shared_ptr<NpcRecord> {
  auto npc = std::make_shared<daedalus::INpc>();
  owner.hnpc = npc;
  npc->user_ptr = &owner;
  npc->id = int32_t(instance & 0x7FFFFFFF);
  npc->wp = std::string(waypoint);
  // Expose the instance symbol before running the script constructor so Mdl_SetVisualBody
  // can resolve custom character heads and GRM2 hair during new-game NPC creation.
  kind = (instance!=size_t(-1) && instance<=UINT32_MAX) ? uint32_t(instance) : npc->symbol_index();
  if(instance!=size_t(-1))
    initializeInstanceNpc(npc,instance);
  kind = npc->symbol_index();
  return npc;
  }

uint32_t GameScript::initializeInstanceNpc(const std::shared_ptr<NpcRecord>& record, size_t instance) {
  auto npc = std::static_pointer_cast<NpcInstance>(record);
  initializeInstanceNpc(npc,instance);
  return npc->symbol_index();
  }

void GameScript::initializeInstanceNpc(const std::shared_ptr<NpcInstance>& npc, size_t instance) {
  LoadProbe::Startup::Detail::Scope detail("npc_init",[&] { return std::string(storyNpcName(uint32_t(instance))); });
  LoadProbe::Startup::Scope startupProbe(LoadProbe::Startup::Script);
  if(instance>UINT32_MAX)
    throw BaseStore::Error("Invalid NPC identity");
  const auto id = uint32_t(instance);

  if(id >= modkit::ContentRegistry::ModNpcIdBase) {
    const auto* arch = owner.contentRegistry().findNpcByRuntimeId(id);
    if(arch == nullptr || arch->disabled)
      throw BaseStore::Error("Unknown or disabled mod NPC identity " + std::to_string(id));

    npc->setRecordIdentity(id);
    npc->id           = int32_t(id & 0x7FFFFFFFu);
    npc->name[0]      = arch->name.empty() ? arch->id : arch->name;
    npc->guild        = int32_t(std::min<uint32_t>(arch->guild, GuildRecord::count - 1));
    npc->level        = arch->level;
    npc->fight_tactic = arch->fightTactic;
    npc->type         = arch->isBoss ? NpcType::G2_MAIN : NpcType::G2_AMBIENT;
    npc->voice        = 1;
    npc->damage_type  = 2;
    npc->senses       = 1 | 2 | 4; // SEE | HEAR | SMELL
    npc->senses_range = 2000;

    auto getAttr = [&](const char* k, int32_t defVal) {
      auto it = arch->attrs.find(k);
      return it != arch->attrs.end() ? it->second : defVal;
      };
    npc->attribute[ATR_HITPOINTS]    = getAttr("hp",       100);
    npc->attribute[ATR_HITPOINTSMAX] = getAttr("hp_max",   npc->attribute[ATR_HITPOINTS]);
    npc->attribute[ATR_MANA]         = getAttr("mana",     50);
    npc->attribute[ATR_MANAMAX]      = getAttr("mana_max", npc->attribute[ATR_MANA]);
    npc->attribute[ATR_STRENGTH]     = getAttr("str",      15);
    npc->attribute[ATR_DEXTERITY]    = getAttr("dex",      15);

    auto setProt = [&](const char* k, Protection p) {
      if(auto it = arch->protections.find(k); it != arch->protections.end())
        npc->protection[p] = it->second;
      };
    setProt("edge",  PROT_EDGE);
    setProt("blunt", PROT_BLUNT);
    setProt("point", PROT_POINT);
    setProt("fire",  PROT_FIRE);
    setProt("magic", PROT_MAGIC);
    setProt("fall",  PROT_FALL);

    if(npc->user_ptr != nullptr) {
      if(Npc* actor = findNpc(npc)) {
        applyModNpcVisual(*actor, *arch);

        auto resolveItemRtId = [&](std::string_view itemId) -> std::optional<uint32_t> {
          if(auto rtId = owner.contentRegistry().runtimeIdOfItem(itemId))
            return rtId;
          const size_t idx = findSymbolIndex(itemId);
          if(idx != size_t(-1) && idx <= UINT32_MAX)
            return uint32_t(idx);
          return std::nullopt;
          };
        for(const auto& itemId : arch->equipment) {
          if(auto rtId = resolveItemRtId(itemId)) {
            if(actor->itemCount(*rtId) == 0)
              actor->addItem(*rtId, 1);
            actor->useItem(*rtId, Item::NSLOT, true);
            }
          }
        for(const auto& entry : arch->inventory) {
          if(entry.count == 0)
            continue;
          if(auto rtId = resolveItemRtId(entry.itemId))
            actor->addItem(*rtId, entry.count);
          }
        }
      }
    return;
    }

  const auto model = npcTemplateId(id);
  auto* alias = ownedInstance(id);
  if(!model || alias==nullptr)
    throw BaseStore::Error("Unknown NPC identity "+std::to_string(id));

  npc->setRecordIdentity(id);
  *alias = npc;
  struct RestoreObject {
    ScriptVars::Object& slot;
    ScriptVars::Object previous;
    ~RestoreObject() { slot = std::move(previous); }
    };
  RestoreObject context{storyActorSlot("SELF"), std::exchange(storyActorSlot("SELF"), std::static_pointer_cast<NpcInstance>(npc))};
  // The authored constructor can name its own template when instantiating a director NPC.
  auto& ctorSlot = *ownedInstance(*model);
  RestoreObject constructor{ctorSlot, std::exchange(ctorSlot, std::static_pointer_cast<NpcInstance>(npc))};
  initializeNpcDefinition(npc,*model);

  if(!patchedNpcFields.empty()) {
    auto pIt = patchedNpcFields.find(id);
    if(pIt == patchedNpcFields.end() && *model != id)
      pIt = patchedNpcFields.find(*model);
    if(pIt != patchedNpcFields.end()) {
      if(const auto* arch = owner.contentRegistry().findNpcByRuntimeId(pIt->first)) {
        bool applyVisual = false;
        bool applyEquip  = false;
        bool applyInv    = false;
        for(const auto& [field, op] : pIt->second) {
          if(field == "name")
            npc->name[0] = arch->name;
          else if(field == "guild")
            npc->guild = int32_t(std::min<uint32_t>(arch->guild, GuildRecord::count - 1));
          else if(field == "level")
            npc->level = arch->level;
          else if(field == "fight_tactic")
            npc->fight_tactic = arch->fightTactic;
          else if(field == "is_boss")
            npc->type = arch->isBoss ? NpcType::G2_MAIN : NpcType::G2_AMBIENT;
          else if(field == "attrs") {
            for(const auto& [ak, av] : arch->attrs)
              applyNpcAttrKey(*npc, ak, av);
            } else if(field.starts_with("attrs.")) {
            const std::string ak = field.substr(6);
            if(auto aIt = arch->attrs.find(ak); aIt != arch->attrs.end())
              applyNpcAttrKey(*npc, ak, aIt->second);
            } else if(field == "protections") {
            if(op == "set")
              std::fill(std::begin(npc->protection), std::end(npc->protection), 0);
            for(const auto& [pk, pv] : arch->protections)
              applyNpcProtKey(*npc, pk, pv);
            } else if(field.starts_with("protections.")) {
            const std::string pk = field.substr(12);
            auto prIt = arch->protections.find(pk);
            applyNpcProtKey(*npc, pk, prIt != arch->protections.end() ? prIt->second : 0);
            } else if(field == "model" || field == "glb" || field == "skeleton") {
            applyVisual = true;
            } else if(field == "equipment" || field.starts_with("equipment.") || field.starts_with("equipment[")) {
            applyEquip = true;
            } else if(field == "inventory" || field.starts_with("inventory.") || field.starts_with("inventory[")) {
            applyInv = true;
            }
          }
        if((applyVisual || applyEquip || applyInv) && npc->user_ptr != nullptr) {
          if(Npc* actor = findNpc(npc)) {
            if(applyVisual)
              applyModNpcVisual(*actor, *arch);
            auto resolveItemRtId = [&](std::string_view itemId) -> std::optional<uint32_t> {
              if(auto rtId = owner.contentRegistry().runtimeIdOfItem(itemId))
                return rtId;
              const size_t idx = findSymbolIndex(itemId);
              if(idx != size_t(-1) && idx <= UINT32_MAX)
                return uint32_t(idx);
              return std::nullopt;
              };
            if(applyEquip || applyInv) {
              struct ExistingItem {
                modkit::ItemUid uid;
                size_t          clsId    = 0;
                uint32_t        count    = 0;
                bool            equipped = false;
                };
              std::vector<ExistingItem> toRemove;
              for(auto it = actor->inventory().iterator(Inventory::T_Inventory); it.isValid(); ++it) {
                const bool eq = it.isEquipped();
                if((applyEquip && eq) || (applyInv && !eq))
                  toRemove.push_back(ExistingItem{it->uid(), it->clsId(), uint32_t(it.count()), eq});
                }
              for(const auto& item : toRemove) {
                if(item.equipped) {
                  if(item.uid.valid())
                    actor->unequipItemByUid(item.uid);
                  else
                    actor->unequipItem(item.clsId);
                  }
                if(item.count > 0) {
                  if(item.uid.valid())
                    actor->delItemByUid(item.uid, item.count);
                  else
                    actor->delItem(item.clsId, item.count);
                  }
                }
              }
            if(applyEquip) {
              for(const auto& itemId : arch->equipment) {
                if(auto rtId = resolveItemRtId(itemId)) {
                  if(actor->itemCount(*rtId) == 0)
                    actor->addItem(*rtId, 1);
                  actor->useItem(*rtId, Item::NSLOT, true);
                  }
                }
              }
            if(applyInv) {
              for(const auto& entry : arch->inventory) {
                if(entry.count == 0)
                  continue;
                if(auto rtId = resolveItemRtId(entry.itemId))
                  actor->addItem(*rtId, entry.count);
                }
              }
            }
          }
        }
      }
    }

  if(npc->daily_routine!=0) {
    const auto routine = routineDefinitions.routines.find(uint32_t(npc->daily_routine));
    if(routine==routineDefinitions.routines.end())
      throw BaseStore::Error("Missing prepared daily routine ID "+std::to_string(npc->daily_routine));
    addPreparedRoutine(findNpc(npc),routine->second);
    }
  }

auto GameScript::loadNpc(Serialize& fin, Npc* owner, uint32_t& kind) -> std::shared_ptr<NpcRecord> {
  auto npc = std::make_shared<daedalus::INpc>();
  if(owner!=nullptr)
    owner->hnpc = npc;
  npc->user_ptr = owner;
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  const bool savedAsModNpc = (originalSymbol >= modkit::ContentRegistry::ModNpcIdBase);
  symbol = this->owner.remapSavedNpcId(originalSymbol);
  const auto source = savedAsModNpc ? Serialize::RecordSource::Mod : Serialize::RecordSource::Gothic;

  if(symbol >= modkit::ContentRegistry::ModNpcIdBase) {
    if(this->owner.contentRegistry().findNpcByRuntimeId(symbol) != nullptr) {
      npc->setRecordIdentity(symbol);
      kind = npc->symbol_index();
      fin.readNpc(*npc, source);
      return npc;
      }
    if(savedAsModNpc) {
      npc->setRecordIdentity(symbol);
      kind = symbol;
      fin.readNpc(*npc, source);
      return npc;
      }
    }

  auto* alias = ownedInstance(symbol);
  if(alias==nullptr || !npcTemplateId(symbol)) {
    if(savedAsModNpc) {
      npc->setRecordIdentity(uint32_t(-1));
      kind = uint32_t(-1);
      fin.readNpc(*npc, source);
      return npc;
      }
    throw BaseStore::Error("Unknown NPC identity in save: "+std::to_string(symbol));
    }
  npc->setRecordIdentity(symbol);
  *alias = npc;
  kind = npc->symbol_index();
  fin.readNpc(*npc, source);
  return npc;
  }

void GameScript::bindNpc(const std::shared_ptr<NpcRecord>& record) {
  auto npc = std::static_pointer_cast<NpcInstance>(record);
  if(auto* alias = ownedInstance(npc->symbol_index()))
    *alias = npc;
  }

auto GameScript::copyNpc(const std::shared_ptr<NpcRecord>& record) -> std::shared_ptr<NpcRecord> {
  return std::make_shared<daedalus::INpc>(*std::static_pointer_cast<daedalus::INpc>(record));
  }

void GameScript::restoreNpc(const std::shared_ptr<NpcRecord>& dst, const std::shared_ptr<NpcRecord>& src, Npc& owner) {
  auto npc = std::static_pointer_cast<daedalus::INpc>(dst);
  *npc = *std::static_pointer_cast<daedalus::INpc>(src);
  npc->user_ptr = &owner;
  }

void GameScript::detachNpc(const std::shared_ptr<NpcRecord>& record, Npc& owner) {
  auto npc = std::static_pointer_cast<daedalus::INpc>(record);
  if(npc && npc->user_ptr==&owner)
    npc->user_ptr = nullptr;
  }

Npc* GameScript::findNpc(NpcRecord* record) {
  return record==nullptr ? nullptr : static_cast<Npc*>(static_cast<daedalus::INpc*>(record)->user_ptr);
  }

void GameScript::loadNativeAmbientInfos() {
  using Actor = std::shared_ptr<NpcInstance>;
  constexpr uint32_t ambient = 1u<<uint32_t(NpcType::G2_AMBIENT);
  constexpr uint32_t oldCamp = 1u<<uint32_t(NpcType::G2_OC_AMBIENT);
  constexpr uint32_t banditCamp = 1u<<uint32_t(NpcType::G2_BL_AMBIENT);
  constexpr uint32_t valley = 1u<<uint32_t(NpcType::G2_TAL_AMBIENT);
  constexpr int32_t anyVoice = -1;
  static constexpr struct Selector {
    int32_t guild;
    uint32_t types;
    int32_t voice;
    std::string_view suffix;
    } selectors[] = {
    {GIL_VLK, ambient, 1,  "VLK_1"},
    {GIL_VLK, ambient, 6,  "VLK_6"},
    {GIL_VLK, ambient, 8,  "VLK_8"},
    {GIL_VLK, ambient, 16, "VLK_16"},
    {GIL_VLK, ambient, 17, "VLK_17"},
    {GIL_MIL, ambient, 6, "MIL_6"},
    {GIL_MIL, ambient, 7, "MIL_7"},
    {GIL_MIL, oldCamp, 1, "OCVLK_1"},
    {GIL_MIL, oldCamp, 6, "OCVLK_6"},
    {GIL_PAL, ambient, 4,  "PAL_4"},
    {GIL_PAL, ambient, 9,  "PAL_9"},
    {GIL_PAL, ambient, 12, "PAL_12"},
    {GIL_PAL, oldCamp, 4, "OCPAL_4"},
    {GIL_PAL, oldCamp, 9, "OCPAL_9"},
    {GIL_BAU, ambient, 1,  "BAU_1"},
    {GIL_BAU, ambient, 7,  "BAU_7"},
    {GIL_BAU, ambient, 13, "BAU_13"},
    {GIL_BAU, ambient, 16, "BAU_16"},
    {GIL_SLD, ambient, 6, "SLD_6"},
    {GIL_SLD, ambient, 7, "SLD_7"},
    {GIL_NOV, ambient, 3, "NOV_3"},
    {GIL_NOV, ambient, 8, "NOV_8"},
    {GIL_PIR, ambient, 6, "ADDON_PIR_6"},
    {GIL_PIR, ambient, 7, "ADDON_PIR_7"},
    {GIL_OUT, ambient, 1,  "OUT_1"},
    {GIL_OUT, ambient, 7,  "OUT_7"},
    {GIL_OUT, ambient, 13, "OUT_13"},
    {GIL_OUT, oldCamp, 4, "OWPAL_4"},
    {GIL_STRF, ambient|oldCamp, 1,  "STRF_1"},
    {GIL_STRF, ambient|oldCamp, 13, "STRF_13"},
    {GIL_STRF, banditCamp, anyVoice,"ADDON_SKLAVEN_3"},
    {GIL_BDT, ambient|oldCamp, 1,  "BDT_1"},
    {GIL_BDT, ambient|oldCamp, 13, "BDT_13"},
    {GIL_BDT, banditCamp, 1,  "ADDON_BL_BDT_1"},
    {GIL_BDT, banditCamp, 13, "ADDON_BL_BDT_13"},
    {GIL_BDT, valley, 1,  "ADDON_TAL_BDT_1"},
    {GIL_BDT, valley, 13, "ADDON_TAL_BDT_13"},
    {GIL_DMT, ambient|oldCamp, 19, {}},
    };
  const auto assign = [](const Actor& actor, const auto& apply) {
    if(actor==nullptr || uint32_t(actor->type)>=32u)
      return;
    const auto typeBit = 1u<<uint32_t(actor->type);
    for(size_t i=0; i<std::size(selectors); ++i) {
      const auto& selector = selectors[i];
      if(actor->guild==selector.guild && (selector.types&typeBit)!=0 &&
         (selector.voice==anyVoice || actor->voice==selector.voice))
        apply(i);
      }
    };
  const auto* catalog = baseNativeCatalog();
  const auto ambientData = DialogInfoData::loadAmbient(Resources::baseDir(),catalog->profile->gameSha256);
  if(!ambientData)
    throw BaseStore::Error("native base is missing stock ambient dialog bindings");
  struct Binding {
    ScriptVars::Object* savedActor = nullptr;
    std::vector<uint32_t> topics;
    };
  std::array<Binding,std::size(selectors)> bindings;
  for(size_t i=0; i<std::size(selectors); ++i) {
    if(selectors[i].suffix.empty())
      continue;
    const auto name = std::string("B_ASSIGNAMBIENTINFOS_").append(selectors[i].suffix);
    const auto found = ambientData->find(name);
    if(found==ambientData->end())
      throw BaseStore::Error("missing stock ambient dialog binding: "+name);
    const auto alias = runtimeState.id(name+".SLF");
    auto& binding = bindings[i];
    binding.savedActor = alias==found->second.actor ? storyOwnedInstance(name+".SLF") : nullptr;
    if(binding.savedActor==nullptr || std::ranges::any_of(found->second.topics,[&](uint32_t id) {
          return NativeBaseCatalog::findIdentity(catalog->identities.dialogs,id)==nullptr;
          }))
      throw BaseStore::Error("invalid stock ambient dialog binding: "+name);
    binding.topics = found->second.topics;
    }
  auto* savedActor = &storyActorSlot("B_ASSIGNAMBIENTINFOS.SLF");
  nativeExternals.insert_or_assign("B_ASSIGNAMBIENTINFOS",storygraph::makeNativeInternal(std::function<void(Actor)>{
    [this,savedActor,assign,bindings=std::move(bindings)](const Actor& actor) {
      *savedActor = actor;
      assign(actor,[&](size_t i) {
        const auto& binding = bindings[i];
        if(binding.savedActor==nullptr) {
          assignDementorTalk(actor);
          return;
          }
        *binding.savedActor = actor;
        const auto owner = hlp_getinstanceid(actor);
        for(auto id : binding.topics) {
          auto* info = findInfo(id);
          if(info==nullptr)
            throw std::runtime_error("missing loaded stock ambient dialog "+std::to_string(id));
          info->npc = owner;
          }
        });
      }}));
  }

void GameScript::readDialogInfos() {
  const auto* catalog = baseNativeCatalog();
  const auto rows = DialogInfoData::load(Resources::baseDir(),catalog->profile->gameSha256);
  if(!rows)
    throw BaseStore::Error("native base is missing stock dialog definitions");

  using Info = DialogInstance;
  static constexpr std::array<int32_t Info::*,DialogInfoData::memberNames.size()> members = {
    &Info::npc, &Info::nr, &Info::important, &Info::condition, &Info::information,
    nullptr, // DESCRIPTION holds text or a lesson expression.
    &Info::trade, &Info::permanent
    };

  const auto setLessonInt = [&](std::string_view name, int32_t value) {
    if(!setGlobalIntSymbol(name,value))
      throw BaseStore::Error("native dialog definition needs lesson state "+std::string(name));
    };
  const auto lessonString = [&](std::string_view name) -> std::string& {
    auto* slot = std::get_if<ScriptVars::Array<std::string>>(runtimeState.find(name));
    if(slot==nullptr || slot->values.size()!=1)
      throw BaseStore::Error("native dialog definition needs lesson state "+std::string(name));
    return slot->values.front();
    };
  const auto lessonCaption = [&](const DialogInfoData::Lesson& lesson) -> std::string_view {
    setLessonInt("B_GETLEARNCOSTTALENT.SKILL",lesson.skill);
    setLessonInt("B_GETLEARNCOSTTALENT.TALENT",lesson.talent);
    storyActorSlot("B_GETLEARNCOSTTALENT.OTH") = storyActorSlot("OTHER");

    const auto cost = fixedTalentLearnCost(lesson.talent,lesson.skill);
    setLessonInt("B_GETLEARNCOSTTALENT.KOSTEN",cost);
    setLessonInt("B_BUILDLEARNSTRING.KOSTEN",cost);

    auto& title = lessonString("B_BUILDLEARNSTRING.TEXT");
    auto& result = lessonString("B_BUILDLEARNSTRING.CONCATTEXT");
    const auto costText = stringSymbol("PRINT_KOSTEN",{});
    const auto lp = stringSymbol("PRINT_LP",{});
    if(costText.data()==nullptr || lp.data()==nullptr)
      throw BaseStore::Error("native dialog definition needs the stock lesson caption constants");
    title = lesson.title;
    result = title;
    result.append(costText).append(std::to_string(cost)).append(lp);
    return result;
    };

  dialogsInfo.reserve(rows->size());
  const auto read = [&](uint32_t id, const std::string& name, const std::shared_ptr<Info>& info) {
    const auto fields = rows->find(id);
    if(fields==rows->end())
      throw BaseStore::Error("dialog infos: missing instance "+name);
    for(const auto& field : fields->second) {
      if(const auto number = members[field.member]) {
        const auto* value = std::get_if<int32_t>(&field.value);
        if(value==nullptr)
          throw BaseStore::Error("dialog infos: invalid numeric field for "+name);
        (*info).*number = *value;
        } else if(const auto* title = std::get_if<std::string>(&field.value)) {
        info->description = *title;
        } else if(const auto* lesson = std::get_if<DialogInfoData::Lesson>(&field.value)) {
        info->description = lessonCaption(*lesson);
        } else {
        throw BaseStore::Error("dialog infos: invalid description for "+name);
        }
      }
    dialogsInfo.push_back(info);
    };
  for(const auto& dialog : catalog->identities.dialogs) {
    auto* alias = ownedInstance(dialog.id);
    if(alias==nullptr)
      throw BaseStore::Error("dialog infos: invalid native identity "+dialog.name);
    auto info = std::make_shared<Info>();
    info->setRecordIdentity(dialog.id);
    read(dialog.id,dialog.name,info);
    *alias = std::move(info);
    }
  if(dialogsInfo.size()!=rows->size())
    throw BaseStore::Error("dialog infos: unexpected instance in stock records");
  }

void GameScript::setNpcInfoKnown(const NpcRecord& npc, const daedalus::IInfo& info) {
  const auto actor = static_cast<const daedalus::INpc&>(npc).symbol_index();
  if(actor!=uint32_t(-1) && info.symbol_index()!=uint32_t(-1))
    dlgKnownInfos.emplace(actor,info.symbol_index());
  }

bool GameScript::markNpcInfoKnown(const Npc& npc, std::string_view name) {
  const auto* info = storyDialog(name);
  if(info==nullptr)
    return false;
  setNpcInfoKnown(*npc.handlePtr(),*info);
  return true;
  }

bool GameScript::doesNpcKnowInfo(const NpcRecord& npc, size_t infoInstance) const {
  const auto actor = static_cast<const daedalus::INpc&>(npc).symbol_index();
  return dlgKnownInfos.contains({actor,infoInstance});
  }

const DialogInstance* GameScript::storyDialog(std::string_view name) const {
  const auto* dialog = NativeBaseCatalog::findIdentity(baseNativeCatalog()->identities.dialogs,name);
  if(dialog==nullptr)
    return nullptr;
  const auto* alias = std::get_if<ScriptVars::Object>(runtimeState.find(dialog->id));
  return alias!=nullptr ? dynamic_cast<const DialogInstance*>(alias->get()) : nullptr;
  }

std::string_view GameScript::storyDialogName(uint32_t id) const {
  const auto* dialog = NativeBaseCatalog::findIdentity(baseNativeCatalog()->identities.dialogs,id);
  return dialog!=nullptr ? std::string_view(dialog->name) : std::string_view{};
  }

std::optional<uint32_t> GameScript::storyDialogFunction(std::string_view name, bool condition) const {
  const auto* info = storyDialog(name);
  if(info==nullptr)
    return std::nullopt;
  const auto function = condition ? info->condition : info->information;
  return function>0 ? std::optional<uint32_t>(uint32_t(function)) : std::nullopt;
  }

auto GameScript::createItem(Item& owner, size_t instance, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  auto item = std::make_shared<daedalus::IItem>();
  owner.hitem = item;
  item->user_ptr = &owner;
  kind = uint32_t(instance);
  initializeInstanceItem(item,instance);
  kind = item->symbol_index();
  return item;
  }

auto GameScript::createItem(size_t instance) -> std::shared_ptr<ItemRecord> {
  auto item = std::make_shared<daedalus::IItem>();
  initializeInstanceItem(item,instance);
  return item;
  }

auto GameScript::loadItem(Serialize& fin, Item& owner, uint32_t& kind) -> std::shared_ptr<ItemRecord> {
  auto item = std::make_shared<daedalus::IItem>();
  owner.hitem = item;
  item->user_ptr = &owner;
  uint32_t symbol = 0;
  fin.read(symbol);
  const uint32_t originalSymbol = symbol;
  const bool savedAsModItem = (originalSymbol >= modkit::ContentRegistry::ModItemIdBase);
  symbol = this->owner.remapSavedItemId(originalSymbol);
  const auto source = savedAsModItem ? Serialize::RecordSource::Mod : Serialize::RecordSource::Gothic;

  const auto& reg = this->owner.contentRegistry();
  const auto* modArch = (symbol >= modkit::ContentRegistry::ModItemIdBase)
                          ? reg.findItemByRuntimeId(symbol)
                          : nullptr;
  const bool removedOrDisabled =
      disabledItemRuntimeIds.contains(symbol) ||
      (symbol >= modkit::ContentRegistry::ModItemIdBase && (modArch == nullptr || modArch->disabled));
  const bool canBind = !removedOrDisabled &&
                       ((symbol >= modkit::ContentRegistry::ModItemIdBase)
                          ? true
                          : (ownedInstance(symbol) != nullptr &&
                             (itemDefinitions.items.contains(symbol) || itemDefinitions.brokenEye == symbol)));
  if(!canBind) {
    ItemRecord scratch;
    fin.readItem(scratch, source);
    item->setRecordIdentity(uint32_t(-1));
    kind = uint32_t(-1);
    return item;
    }

  bindPreparedItem(item,symbol);
  kind = item->symbol_index();
  fin.readItem(*item, source);
  return item;
  }

void GameScript::attachItem(const std::shared_ptr<ItemRecord>& record, Item& owner) {
  std::static_pointer_cast<daedalus::IItem>(record)->user_ptr = &owner;
  }
