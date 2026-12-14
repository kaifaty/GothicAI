#include "rpg_effects.h"

#include "game/gamehost.h"
#include "game/gamerules.h"
#include "game/rpgvocabulary.h"
#include "game/serialize.h"
#include "gameservices.h"
#include "graphics/visualfx.h"
#include "modhost.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/statuseffects.h"
#include "world/waypoint.h"
#include "world/world.h"
#include "worldadapter.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <sstream>

namespace modkit {

namespace {

// Standard Gothic 2 AIVAR constants (matching Constants.d / AI_Constants.d).
constexpr int32_t  kAivGuardpassageStatus = 7;
constexpr int32_t  kAivSummonedByPc       = 20;
constexpr int32_t  kAivSpellLevel         = 88;

std::string toLowerAscii(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for(char c : sv)
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  return out;
  }

std::string toUpperAscii(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for(char c : sv)
    out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
  return out;
  }

bool containsCi(std::string_view haystack, std::string_view needle) {
  if(needle.empty())
    return true;
  if(haystack.size() < needle.size())
    return false;
  const std::string h = toLowerAscii(haystack);
  const std::string n = toLowerAscii(needle);
  return h.find(n) != std::string::npos;
  }

std::optional<Attribute> parseAttribute(std::string_view name) {
  const std::string k = toLowerAscii(name);
  if(k == "hp" || k == "atr_hitpoints")          return ATR_HITPOINTS;
  if(k == "hp_max" || k == "atr_hitpoints_max")  return ATR_HITPOINTSMAX;
  if(k == "mana" || k == "atr_mana")             return ATR_MANA;
  if(k == "mana_max" || k == "atr_mana_max")     return ATR_MANAMAX;
  if(k == "str" || k == "atr_strength")          return ATR_STRENGTH;
  if(k == "dex" || k == "atr_dexterity")         return ATR_DEXTERITY;
  if(k == "regen_hp" || k == "atr_regenerate_hp")     return ATR_REGENERATEHP;
  if(k == "regen_mana" || k == "atr_regenerate_mana") return ATR_REGENERATEMANA;
  return std::nullopt;
  }

std::optional<Protection> parseProtection(std::string_view name) {
  const std::string k = toLowerAscii(name);
  if(k == "barrier" || k == "prot_barrier") return PROT_BARRIER;
  if(k == "blunt"   || k == "prot_blunt")   return PROT_BLUNT;
  if(k == "edge"    || k == "prot_edge")    return PROT_EDGE;
  if(k == "fire"    || k == "prot_fire")    return PROT_FIRE;
  if(k == "fly"     || k == "prot_fly")     return PROT_FLY;
  if(k == "magic"   || k == "prot_magic")   return PROT_MAGIC;
  if(k == "point"   || k == "prot_point")   return PROT_POINT;
  if(k == "fall"    || k == "prot_fall")    return PROT_FALL;
  return std::nullopt;
  }

std::optional<Talent> parseTalent(std::string_view name, bool& isFightSkill) {
  isFightSkill = false;
  const std::string k = toLowerAscii(name);
  if(k == "1h" || k == "talent_1h")         { isFightSkill = true; return TALENT_1H; }
  if(k == "2h" || k == "talent_2h")         { isFightSkill = true; return TALENT_2H; }
  if(k == "bow" || k == "talent_bow")       { isFightSkill = true; return TALENT_BOW; }
  if(k == "crossbow" || k == "talent_crossbow") { isFightSkill = true; return TALENT_CROSSBOW; }
  if(k == "picklock" || k == "talent_picklock") return TALENT_PICKLOCK;
  if(k == "mage" || k == "talent_mage")         return TALENT_MAGE;
  if(k == "sneak" || k == "talent_sneak")       return TALENT_SNEAK;
  if(k == "regenerate" || k == "talent_regenerate") return TALENT_REGENERATE;
  if(k == "firemaster" || k == "talent_firemaster") return TALENT_FIREMASTER;
  if(k == "acrobat" || k == "talent_acrobat")       return TALENT_ACROBAT;
  if(k == "pickpocket" || k == "talent_pickpocket") return TALENT_PICKPOCKET;
  if(k == "smith" || k == "talent_smith")           return TALENT_SMITH;
  if(k == "runes" || k == "talent_runes")           return TALENT_RUNES;
  if(k == "alchemy" || k == "talent_alchemy")       return TALENT_ALCHEMY;
  if(k == "trophies" || k == "talent_takeanimaltrophy") return TALENT_TAKEANIMALTROPHY;
  if(k == "wispdetector" || k == "talent_wispdetector") return TALENT_WISPDETECTOR;
  return std::nullopt;
  }

uint32_t parseStatusTagMask(std::string_view raw) {
  if(raw.empty())
    return 0u;
  const std::string k = toLowerAscii(raw);
  if(k == "all")      return 0xFFFFFFFFu;
  if(k == "buff")     return StatusTag::Buff;
  if(k == "debuff")   return StatusTag::Debuff;
  if(k == "fire")     return StatusTag::Fire;
  if(k == "frost")    return StatusTag::Frost;
  if(k == "poison")   return StatusTag::Poison;
  if(k == "bleed")    return StatusTag::Bleed;
  if(k == "wet")      return StatusTag::Wet;
  if(k == "electric") return StatusTag::Electric;
  if(k == "stun")     return StatusTag::Stun;
  if(k == "slow")     return StatusTag::Slow;
  if(k == "haste")    return StatusTag::Haste;
  if(k == "shield")   return StatusTag::Shield;
  if(k == "dot")      return StatusTag::DoT;
  if(k == "hot")      return StatusTag::HoT;
  if(k == "magic")    return StatusTag::Magic;
  if(k == "alchemy")  return StatusTag::Alchemy;
  return 0u;
  }

void applyProtectionDeltaWrap(Npc& actor, Protection p, int32_t delta) {
  if(delta == 0 || size_t(p) >= PROT_MAX)
    return;
  auto& prot = actor.handle().protection[p];
  prot = int32_t(uint32_t(prot) + uint32_t(delta));
  }

void applySingleEquipEffect(Npc& actor, const ItemEquipEffectDef& eff, int32_t signMultiplier) {
  if(eff.playerOnly && !actor.isPlayer())
    return;
  const int32_t amount = eff.amount * signMultiplier;
  if(eff.type == "protection_delta") {
    if(toLowerAscii(eff.stat) == "all") {
      for(size_t i = 0; i < PROT_MAX; ++i)
        applyProtectionDeltaWrap(actor, Protection(i), amount);
      } else if(auto p = parseProtection(eff.stat)) {
      applyProtectionDeltaWrap(actor, *p, amount);
      }
    }
  else if(eff.type == "stat_delta") {
    if(auto a = parseAttribute(eff.stat)) {
      if(eff.directWrite) {
        int32_t& val = actor.handle().attribute[*a];
        val += amount;
        if(eff.minValue.has_value() && val < *eff.minValue)
          val = *eff.minValue;
        } else {
        actor.changeAttribute(*a, amount, false);
        }
      }
    }
  else if(eff.type == "talent_delta") {
    bool isFightSkill = false;
    if(auto t = parseTalent(eff.stat, isFightSkill)) {
      if(isFightSkill && size_t(*t) < NpcRecord::hitchance_count) {
        auto& hc = actor.handle().hitchance[*t];
        hc += amount;
        const int32_t skill = (hc >= 60) ? 2 : (hc >= 30 ? 1 : 0);
        actor.setTalentSkill(*t, skill);
        } else {
        actor.setTalentSkill(*t, actor.talentSkill(*t) + amount);
        }
      }
    }
  }

void spawnSimpleVfxAndSfx(Npc& actor, std::string_view vfxName, std::string_view sfxName) {
  if(!vfxName.empty()) {
    if(auto* gs = GameServices::tryInst()) {
      if(const VisualFx* vfx = gs->loadVisualFx(vfxName))
        actor.startEffect(actor, *vfx);
      }
    }
  if(!sfxName.empty())
    actor.emitSoundEffect(sfxName, 2500.f, true);
  }

std::string resolveDocTextArg(const ItemDocumentArg& arg, const IScriptSymbolBridge* bridge) {
  if(const auto* s = std::get_if<std::string>(&arg)) {
    if(bridge != nullptr && !s->empty()) {
      if(auto txt = bridge->getText(*s))
        return *txt;
      }
    return *s;
    }
  if(const auto* i = std::get_if<int32_t>(&arg))
    return std::to_string(*i);
  return {};
  }

int32_t resolveDocIntArg(const ItemDocumentArg& arg, const IScriptSymbolBridge* bridge, int32_t fallback = 0) {
  if(const auto* i = std::get_if<int32_t>(&arg))
    return *i;
  if(const auto* s = std::get_if<std::string>(&arg)) {
    if(bridge != nullptr && !s->empty()) {
      if(auto v = bridge->getInt(*s))
        return *v;
      }
    try {
      return std::stoi(*s);
      } catch(...) {
      return fallback;
      }
    }
  return fallback;
  }

bool statusBlocksGuild(const StatusEffectSystem& statuses, std::string_view statusId, uint32_t guild) {
  const StatusDef* def = statuses.findDef(statusId);
  if(def == nullptr || def->immuneGuilds.empty())
    return false;
  for(uint32_t g : def->immuneGuilds) {
    if(g == guild)
      return true;
    }
  return false;
  }

int32_t parseSpellType(std::string_view spellType) {
  const std::string k = toLowerAscii(spellType);
  if(k == "good")    return SPELL_GOOD;
  if(k == "neutral") return SPELL_NEUTRAL;
  return SPELL_BAD;
  }

bool guildMatchesSymbol(const Npc& npc, const IScriptSymbolBridge* bridge,
                        std::string_view sym, int32_t defaultId) {
  const uint32_t g = npc.guild();
  if(bridge != nullptr) {
    if(auto v = bridge->getInt(sym))
      return int32_t(g) == *v;
    }
  const int32_t resolved = npc.world().rules().intSymbol(sym, defaultId);
  return resolved >= 0 && int32_t(g) == resolved;
  }

bool isUndeadNpc(const Npc& npc, const IScriptSymbolBridge* bridge) {
  const uint32_t g = npc.guild();
  if(npc.world().rules().guildTraits().has(int64_t(g), GuildTraits::Undead) ||
     guildMatchesSymbol(npc, bridge, "GIL_UNDEADORC", 61))
    return true;
  if(bridge == nullptr &&
     (g == 20u || g == 21u || g == 31u || g == 32u || g == 33u || g == 34u || g == 37u))
    return true;
  if(bridge != nullptr) {
    const auto& h = npc.handlePtr();
    if(auto id = bridge->getInt("ID_DRAGON_UNDEAD"); id && h && h->aivar[43] == *id)
      return true;
    } else if(containsCi(npc.world().npcSymbolName(&npc), "dragon_undead")) {
    return true;
    }
  return false;
  }

bool isEvilNpc(const Npc& npc, const IScriptSymbolBridge* bridge) {
  if(isUndeadNpc(npc, bridge))
    return true;
  const uint32_t g = npc.guild();
  if(npc.world().rules().guildTraits().has(int64_t(g), GuildTraits::Dragon) ||
     guildMatchesSymbol(npc, bridge, "GIL_SUMMONED_DEMON", 44) ||
     guildMatchesSymbol(npc, bridge, "GIL_DEMON", 43) ||
     guildMatchesSymbol(npc, bridge, "GIL_DRACONIAN", 62) ||
     guildMatchesSymbol(npc, bridge, "GIL_ORC", 59) ||
     guildMatchesSymbol(npc, bridge, "GIL_DRAGON", 47) ||
     guildMatchesSymbol(npc, bridge, "GIL_DMT", 11))
    return true;
  if(bridge != nullptr) {
    const auto& h = npc.handlePtr();
    if(auto id = bridge->getInt("ID_TROLL_BLACK"); id && h && h->aivar[43] == *id)
      return true;
    } else if(containsCi(npc.world().npcSymbolName(&npc), "troll_black")) {
    return true;
    }
  return false;
  }

bool isSturdyGuild(const Npc& npc, const IScriptSymbolBridge* bridge) {
  const uint32_t g = npc.guild();
  return npc.world().rules().guildTraits().has(int64_t(g), GuildTraits::Dragon) ||
         guildMatchesSymbol(npc, bridge, "GIL_DRAGON", 47) ||
         guildMatchesSymbol(npc, bridge, "GIL_TROLL", 45) ||
         guildMatchesSymbol(npc, bridge, "GIL_SUMMONED_DEMON", 44) ||
         guildMatchesSymbol(npc, bridge, "GIL_DEMON", 43) ||
         guildMatchesSymbol(npc, bridge, "GIL_SUMMONED_GOLEM", 42) ||
         guildMatchesSymbol(npc, bridge, "GIL_STONEGOLEM", 39);
  }

bool isGateGuardNpc(const Npc& npc) {
  const ScriptFn guardFn = npc.world().rules().findFunction("ZS_GUARD_PASSAGE");
  if(guardFn.isValid())
    return npc.isInState(guardFn.ptr);
  const int32_t idx = npc.world().rules().intSymbol("AIV_Guardpassage_Status", kAivGuardpassageStatus);
  const auto& h = npc.handlePtr();
  if(h && idx >= 0 && idx < int32_t(NpcRecord::aivar_count) && h->aivar[idx] != 0)
    return true;
  return false;
  }

bool isWetNpc(const Npc& npc) {
  return npc.isSwim() || npc.isDive() ||
         npc.world().statuses().hasTag(&npc, StatusTag::Wet);
  }

bool isScriptDownNpc(const Npc& npc) {
  if(npc.isDown())
    return true;
  const ScriptFn sleepFn = npc.world().rules().findFunction("ZS_MAGICSLEEP");
  return sleepFn.isValid() && npc.isInState(sleepFn.ptr);
  }

int32_t resolveManaCostForItem(const SpellDef& def, bool isScroll) {
  if(def.preCastMode == "swarm_scroll_pay_rune")
    return std::max(0, def.costMana);
  if(isScroll)
    return std::max(0, def.scrollManaCost > 0 ? def.scrollManaCost : def.costMana);
  return std::max(0, def.costMana);
  }

int32_t resolveSpellStepCost(const SpellDef& def) {
  if(def.manaPerLevel > 0)
    return def.manaPerLevel;
  if(def.costMana > 0)
    return def.costMana;
  return 15;
  }

void applyStatusIfAllowed(Npc* target, Npc* source, std::string_view statusId) {
  if(target == nullptr || statusId.empty())
    return;
  auto& wrld = target->world();
  wrld.syncModBindingsIfNeeded();
  auto& statuses = wrld.statuses();
  if(statusBlocksGuild(statuses, statusId, target->guild()))
    return;
  statuses.apply(target, statusId, wrld.tickCount(), source);
  }

void wireEffectAdapter(RealWorldAdapter& adapter, Npc& actor, const RpgEffectEnv& env) {
  if(env.symbolBridge != nullptr)
    adapter.setSymbolBridge(env.symbolBridge);
  if(env.documentSink) {
    adapter.setDocumentHandler([sink = env.documentSink, &actor](const DocumentOpenSpec& spec) {
      return sink(actor, spec);
      });
    }
  if(env.printScreenHandler)
    adapter.setPrintScreenHandler(env.printScreenHandler);
  }

} // namespace

// --- ItemEffectRuntime ---

void ItemEffectRuntime::reset() {
  intFlags.clear();
  }

void ItemEffectRuntime::save(Serialize& fout) const {
  std::vector<std::pair<std::string, int32_t>> entries(intFlags.begin(), intFlags.end());
  std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
    return a.first < b.first;
    });
  fout.write(uint32_t(entries.size()));
  for(const auto& [k, v] : entries)
    fout.write(k, v);
  }

void ItemEffectRuntime::load(Serialize& fin) {
  intFlags.clear();
  uint32_t count = 0;
  fin.read(count);
  for(uint32_t i = 0; i < count; ++i) {
    std::string key;
    int32_t     val = 0;
    fin.read(key, val);
    intFlags[normalizeKey(key)] = val;
    }
  }

std::string ItemEffectRuntime::normalizeKey(std::string_view key) {
  return toUpperAscii(key);
  }

int32_t ItemEffectRuntime::getFlag(const IScriptSymbolBridge* bridge, std::string_view key, int32_t fallback) const {
  if(key.empty())
    return fallback;
  if(bridge != nullptr) {
    if(auto v = bridge->getInt(key))
      return *v;
    }
  if(auto it = intFlags.find(normalizeKey(key)); it != intFlags.end())
    return it->second;
  return fallback;
  }

void ItemEffectRuntime::setFlag(IScriptSymbolBridge* bridge, std::string_view key, int32_t value) {
  if(key.empty())
    return;
  if(bridge != nullptr)
    bridge->setInt(key, value);
  intFlags[normalizeKey(key)] = value;
  }

DocumentOpenSpec ItemEffectRuntime::buildDocumentSpec(const ItemDocumentDef& doc, const IScriptSymbolBridge* bridge) {
  DocumentOpenSpec spec;
  spec.isMap = doc.isMap;
  int32_t activePage = 0;

  auto ensurePage = [&](int32_t idx) -> DocumentPageSpec& {
    const size_t want = size_t(std::max<int32_t>(0, idx));
    if(spec.pages.size() <= want)
      spec.pages.resize(want + 1);
    return spec.pages[want];
    };

  for(const auto& call : doc.calls) {
    const std::string fn = toUpperAscii(call.function);
    if(fn == "DOC_SETPAGES" || fn == "DOC_CREATE" || fn == "DOC_CREATEMAP") {
      if(fn == "DOC_CREATEMAP")
        spec.isMap = true;
      int32_t nPages = !call.args.empty() ? resolveDocIntArg(call.args[0], bridge, 1) : 1;
      if(fn == "DOC_SETPAGES" && call.args.size() >= 2)
        nPages = resolveDocIntArg(call.args[1], bridge, 1);
      nPages = std::clamp<int32_t>(nPages, 1, 16);
      if(int32_t(spec.pages.size()) < nPages)
        spec.pages.resize(size_t(nPages));
      }
    else if(fn == "DOC_SETMARGINS") {
      // Handle-free (ItemDefinitions): [page, l, t, r, b, (pixels)] (5 or 6 args, arg[0] is int page)
      // Handle-prefixed (Daedalus):    [doc, page, l, t, r, b, (pixels)] (7 args, or 6 with string handle)
      const bool hasHandle =
          call.args.size() >= 7 ||
          (call.args.size() >= 6 && std::holds_alternative<std::string>(call.args[0]));
      if(hasHandle) {
        const int32_t page = resolveDocIntArg(call.args[1], bridge, activePage);
        auto& pg = ensurePage(page);
        for(size_t i = 0; i < 4 && 2 + i < call.args.size(); ++i)
          pg.margins[i] = resolveDocIntArg(call.args[2 + i], bridge, pg.margins[i]);
        }
      else if(call.args.size() >= 5) {
        const int32_t page = resolveDocIntArg(call.args[0], bridge, activePage);
        auto& pg = ensurePage(page);
        for(size_t i = 0; i < 4 && 1 + i < call.args.size(); ++i)
          pg.margins[i] = resolveDocIntArg(call.args[1 + i], bridge, pg.margins[i]);
        }
      else if(call.args.size() >= 4) {
        auto& pg = ensurePage(activePage);
        for(size_t i = 0; i < 4; ++i)
          pg.margins[i] = resolveDocIntArg(call.args[i], bridge, pg.margins[i]);
        }
      }
    else if(fn == "DOC_SETFONT") {
      if(call.args.size() >= 3) {
        const int32_t page = resolveDocIntArg(call.args[1], bridge, activePage);
        ensurePage(page).font = resolveDocTextArg(call.args[2], bridge);
        }
      else if(call.args.size() == 2) {
        const int32_t page = resolveDocIntArg(call.args[0], bridge, activePage);
        ensurePage(page).font = resolveDocTextArg(call.args[1], bridge);
        }
      else if(!call.args.empty()) {
        ensurePage(activePage).font = resolveDocTextArg(call.args[0], bridge);
        }
      }
    else if(fn == "DOC_SETPAGE" || fn == "DOC_SETBACK") {
      if(fn == "DOC_SETBACK") {
        auto& pg = ensurePage(activePage);
        if(call.args.size() >= 2)
          pg.texture = resolveDocTextArg(call.args[1], bridge);
        else if(!call.args.empty())
          pg.texture = resolveDocTextArg(call.args[0], bridge);
        } else {
        // Handle-prefixed: [doc, page, tex, (scale)] (4 args, or 3 with arg[1] int page)
        // Handle-free:     [page, tex, (scale)]      (3 args with arg[1] string tex, or 2 args)
        const bool hasHandle =
            call.args.size() >= 4 ||
            (call.args.size() == 3 && !std::holds_alternative<std::string>(call.args[1]));
        const size_t base = hasHandle ? 1u : 0u;
        const int32_t page = (base < call.args.size())
                               ? resolveDocIntArg(call.args[base], bridge, activePage)
                               : activePage;
        activePage = std::max<int32_t>(0, page);
        auto& pg = ensurePage(activePage);
        if(base + 1u < call.args.size())
          pg.texture = resolveDocTextArg(call.args[base + 1u], bridge);
        if(base + 2u < call.args.size())
          pg.scale = resolveDocIntArg(call.args[base + 2u], bridge, pg.scale);
        }
      }
    else if(fn == "DOC_SETLEVEL") {
      spec.isMap = true;
      if(call.args.size() >= 2)
        spec.level = resolveDocTextArg(call.args[1], bridge);
      else if(!call.args.empty())
        spec.level = resolveDocTextArg(call.args[0], bridge);
      }
    else if(fn == "DOC_SETLEVELCOORDS") {
      spec.isMap = true;
      const size_t start = call.args.size() >= 5 ? 1u : 0u;
      for(size_t i = 0; i < 4 && start + i < call.args.size(); ++i)
        spec.levelCoords[i] = resolveDocIntArg(call.args[start + i], bridge, 0);
      }
    else if(fn == "DOC_PRINTLINE" || fn == "DOC_PRINTLINES") {
      int32_t     page = activePage;
      std::string text;
      if(call.args.size() >= 3) {
        page = resolveDocIntArg(call.args[1], bridge, activePage);
        text = resolveDocTextArg(call.args[2], bridge);
        }
      else if(call.args.size() == 2) {
        page = resolveDocIntArg(call.args[0], bridge, activePage);
        text = resolveDocTextArg(call.args[1], bridge);
        }
      else if(!call.args.empty()) {
        text = resolveDocTextArg(call.args[0], bridge);
        }
      auto& pg = ensurePage(page);
      if(fn == "DOC_PRINTLINES") {
        std::istringstream iss(text);
        std::string line;
        while(std::getline(iss, line))
          pg.lines.push_back(line);
        if(text.empty())
          pg.lines.emplace_back();
        } else {
        pg.lines.push_back(text);
        }
      }
    }

  if(spec.pages.empty())
    spec.pages.emplace_back();
  return spec;
  }

bool ItemEffectRuntime::executeUse(Npc& actor, Item& item, const ItemArchetype& arch, const RpgEffectEnv& env) {
  auto& wrld = actor.world();
  wrld.syncModBindingsIfNeeded();

  const auto& fx = arch.effects;
  bool dispatchedHook = false;
  bool executedAny    = false;

  auto dispatchUseHook = [&](std::string_view scriptOverride) {
    if(dispatchedHook || env.modHost == nullptr)
      return false;
    const std::string fnName = !scriptOverride.empty() ? std::string(scriptOverride) : fx.onUseScript;
    if(!env.modHost->hasItemUseEffectHook(arch.id) && fnName.empty())
      return false;
    dispatchedHook = true;
    RealWorldAdapter adapter(wrld);
    wireEffectAdapter(adapter, actor, env);
    ItemUseHookInput in;
    in.actor      = actor.entityId();
    in.itemId     = arch.id;
    in.scriptFn   = fnName;
    in.stateIndex = 0;
    in.isPlayer   = actor.isPlayer();
    return env.modHost->dispatchItemUseEffect(adapter, in);
    };

  for(const auto& eff : fx.useEffects) {
    if(eff.type == "restore") {
      if(auto a = parseAttribute(eff.stat)) {
        actor.changeAttribute(*a, eff.amount, false);
        executedAny = true;
        }
      }
    else if(eff.type == "full_restore") {
      const std::string k = toLowerAscii(eff.stat);
      if(k.empty() || k == "hp" || k == "both") {
        const int32_t delta = std::max(0, actor.attribute(ATR_HITPOINTSMAX) - actor.attribute(ATR_HITPOINTS));
        if(delta > 0)
          actor.changeAttribute(ATR_HITPOINTS, delta, false);
        }
      if(k.empty() || k == "mana" || k == "both") {
        const int32_t delta = std::max(0, actor.attribute(ATR_MANAMAX) - actor.attribute(ATR_MANA));
        if(delta > 0)
          actor.changeAttribute(ATR_MANA, delta, false);
        }
      executedAny = true;
      }
    else if(eff.type == "permanent_attr") {
      if(auto a = parseAttribute(eff.stat)) {
        actor.changeAttribute(*a, eff.amount, false);
        executedAny = true;
        }
      if(!eff.refillStat.empty()) {
        if(auto ra = parseAttribute(eff.refillStat))
          actor.changeAttribute(*ra, eff.amount, false);
        }
      }
    else if(eff.type == "apply_status") {
      if(!eff.statusId.empty()) {
        auto& statuses = wrld.statuses();
        if(!statusBlocksGuild(statuses, eff.statusId, actor.guild()))
          statuses.apply(&actor, eff.statusId, wrld.tickCount(), &actor);
        executedAny = true;
        }
      }
    else if(eff.type == "remove_status") {
      if(!eff.statusId.empty()) {
        wrld.statuses().remove(&actor, eff.statusId, wrld.tickCount());
        executedAny = true;
        }
      }
    else if(eff.type == "dispel_tag") {
      const uint32_t mask = parseStatusTagMask(eff.tag);
      if(mask != 0u) {
        wrld.statuses().dispelByTag(&actor, mask, wrld.tickCount());
        executedAny = true;
        }
      }
    else if(eff.type == "script") {
      if(dispatchUseHook(eff.script))
        executedAny = true;
      }
    }

  if(!dispatchedHook && env.modHost != nullptr && env.modHost->hasItemUseEffectHook(arch.id)) {
    if(dispatchUseHook(fx.onUseScript))
      executedAny = true;
    }

  if(fx.document.has_value()) {
    const DocumentOpenSpec spec = buildDocumentSpec(*fx.document, env.symbolBridge);
    if(!fx.document->handleSymbol.empty()) {
      const int32_t nextDocId = std::max<int32_t>(1, getFlag(env.symbolBridge, fx.document->handleSymbol, 0) + 1);
      setFlag(env.symbolBridge, fx.document->handleSymbol, nextDocId);
      }
    if(fx.mapPreset.has_value() && !fx.mapPreset->playerVar.empty())
      setFlag(env.symbolBridge, fx.mapPreset->playerVar, int32_t(item.clsId()));
    if(env.documentSink)
      env.documentSink(actor, spec);
    executedAny = true;
    }
  else if(fx.mapPreset.has_value() && !fx.mapPreset->playerVar.empty()) {
    setFlag(env.symbolBridge, fx.mapPreset->playerVar, int32_t(item.clsId()));
    executedAny = true;
    }

  return executedAny;
  }

void ItemEffectRuntime::applyEquipEffectsList(Npc& actor, Item&, const ItemArchetype& arch,
                                              const std::vector<ItemEquipEffectDef>& list,
                                              bool equip, int32_t signMultiplier,
                                              const RpgEffectEnv& env, bool& dispatchedEquipHook) {
  auto dispatchEquipHook = [&]() {
    if(dispatchedEquipHook || env.modHost == nullptr)
      return;
    const std::string& fnName = equip ? arch.effects.onEquipScript : arch.effects.onUnequipScript;
    const bool hooked = equip ? env.modHost->hasItemEquipHook(arch.id) : env.modHost->hasItemUnequipHook(arch.id);
    if(!hooked && fnName.empty())
      return;
    dispatchedEquipHook = true;
    RealWorldAdapter adapter(actor.world());
    wireEffectAdapter(adapter, actor, env);
    ItemEquipHookInput in;
    in.actor    = actor.entityId();
    in.itemId   = arch.id;
    in.scriptFn = fnName;
    in.equip    = equip;
    in.isPlayer = actor.isPlayer();
    env.modHost->dispatchItemEquip(adapter, in);
    };

  for(const auto& eff : list) {
    if(eff.type == "set_flag") {
      if(eff.playerOnly && !actor.isPlayer())
        continue;
      setFlag(env.symbolBridge, eff.flagName, eff.flagValue);
      }
    else if(eff.type == "script") {
      dispatchEquipHook();
      }
    else {
      applySingleEquipEffect(actor, eff, signMultiplier);
      }
    }
  }

bool ItemEffectRuntime::executeEquipChange(Npc& actor, Item& item, const ItemArchetype& arch,
                                           bool equip, const RpgEffectEnv& env) {
  const auto& fx = arch.effects;
  const auto& list = equip ? fx.equipEffects : fx.unequipEffects;
  bool dispatchedHook = false;

  applyEquipEffectsList(actor, item, arch, list, equip, 1, env, dispatchedHook);

  if(!dispatchedHook && env.modHost != nullptr) {
    const bool hooked = equip ? env.modHost->hasItemEquipHook(arch.id) : env.modHost->hasItemUnequipHook(arch.id);
    if(hooked)
      applyEquipEffectsList(actor, item, arch, {{ItemEquipEffectDef{"script"}}}, equip, 1, env, dispatchedHook);
    }

  // Wispdetector special setup parity.
  const std::string idLower = toLowerAscii(arch.id);
  const std::string eqLower = toLowerAscii(fx.onEquipScript);
  if(idLower == "base_gothic:itmi_wispdetector" || idLower == "base_gothic:itam_addon_wispdetector" ||
     eqLower.find("wispdetector") != std::string::npos) {
    if(actor.isPlayer() && equip && getFlag(env.symbolBridge, "EQUIP_WISPDETECTOR_ONETIME", 0) == 0) {
      setFlag(env.symbolBridge, "WISPSEARCHING", 1);
      setFlag(env.symbolBridge, "EQUIP_WISPDETECTOR_ONETIME", 1);
      actor.setTalentSkill(TALENT_WISPDETECTOR, 1);
      }
    }

  // Armor/belt sets and Adanos artifact sets.
  if(fx.armorSet.has_value()) {
    const ItemSetDef& set = *fx.armorSet;
    auto applySetBonus = [&](bool apply) {
      const int32_t sign = apply ? 1 : -1;
      const bool asymmetricMc = (!apply && set.equipBonus > 0 && set.unequipBonus > 0 && set.equipBonus != set.unequipBonus);
      if(!set.bonusEffects.empty()) {
        if(asymmetricMc) {
          // Preserve G2 ITBE_ADDON_MC unequip asymmetry: edge/blunt/point keep BA_BONUS01, magic/fire use BA_BONUS02.
          for(const auto& be : set.bonusEffects) {
            ItemEquipEffectDef scaled = be;
            const auto p = (be.type == "protection_delta") ? parseProtection(be.stat) : std::nullopt;
            if(p.has_value() && (*p == PROT_MAGIC || *p == PROT_FIRE))
              scaled.amount = (be.amount * set.unequipBonus) / set.equipBonus;
            applySingleEquipEffect(actor, scaled, -1);
            }
          } else {
          for(const auto& be : set.bonusEffects)
            applySingleEquipEffect(actor, be, sign);
          }
        } else {
        const int32_t physDelta = apply ? set.equipBonus : -(set.equipBonus > 0 ? set.equipBonus : set.unequipBonus);
        const int32_t magDelta  = apply ? set.equipBonus : -set.unequipBonus;
        if(physDelta != 0) {
          for(Protection p : {PROT_EDGE, PROT_BLUNT, PROT_POINT})
            applyProtectionDeltaWrap(actor, p, physDelta);
          }
        if(magDelta != 0) {
          for(Protection p : {PROT_MAGIC, PROT_FIRE})
            applyProtectionDeltaWrap(actor, p, magDelta);
          }
        }
      };

    if(set.role == "armor") {
      if(actor.isPlayer()) {
        setFlag(env.symbolBridge, set.armorFlag, equip ? 1 : 0);
        const bool beltOn = !set.beltFlag.empty() && getFlag(env.symbolBridge, set.beltFlag, 0) != 0;
        if(beltOn)
          applySetBonus(equip);
        }
      }
    else if(set.role == "belt") {
      if(set.applyBaseBeforePlayerCheck && !set.baseEffects.empty()) {
        for(const auto& be : set.baseEffects)
          applySingleEquipEffect(actor, be, equip ? 1 : -1);
        }
      if(!set.applyBaseBeforePlayerCheck) {
        setFlag(env.symbolBridge, set.beltFlag, equip ? 1 : 0);
        if(!set.baseEffects.empty()) {
          for(const auto& be : set.baseEffects)
            applySingleEquipEffect(actor, be, equip ? 1 : -1);
          }
        }
      if(actor.isPlayer()) {
        if(set.applyBaseBeforePlayerCheck)
          setFlag(env.symbolBridge, set.beltFlag, equip ? 1 : 0);
        const bool armorOn = !set.armorFlag.empty() && getFlag(env.symbolBridge, set.armorFlag, 0) != 0;
        if(armorOn)
          applySetBonus(equip);
        }
      }
    else if(set.role == "artifact_piece") {
      if(actor.isPlayer()) {
        setFlag(env.symbolBridge, set.pieceFlag, equip ? 1 : 0);
        const bool hasAmulet = !set.amuletFlag.empty() && getFlag(env.symbolBridge, set.amuletFlag, 0) != 0;
        const bool hasR1     = !set.ring1Flag.empty()  && getFlag(env.symbolBridge, set.ring1Flag, 0)  != 0;
        const bool hasR2     = !set.ring2Flag.empty()  && getFlag(env.symbolBridge, set.ring2Flag, 0)  != 0;
        const int32_t rings  = (hasR1 ? 1 : 0) + (hasR2 ? 1 : 0);

        int32_t newVal = 0;
        if(hasAmulet) {
          if(rings >= 2)      newVal = set.amuletSetBonus;
          else if(rings == 1) newVal = set.amuletSingleBonus;
          else                newVal = set.amuletSoloBonus;
          } else {
          if(rings >= 2)      newVal = set.ringDoubleBonus;
          else if(rings == 1) newVal = set.ringSoloBonus;
          else                newVal = 0;
          }

        const int32_t oldVal = !set.valueSymbol.empty() ? getFlag(env.symbolBridge, set.valueSymbol, 0) : 0;
        const int32_t delta  = newVal - oldVal;
        if(!set.oldValueSymbol.empty())
          setFlag(env.symbolBridge, set.oldValueSymbol, oldVal);
        if(!set.newValueSymbol.empty())
          setFlag(env.symbolBridge, set.newValueSymbol, newVal);
        if(!set.valueSymbol.empty())
          setFlag(env.symbolBridge, set.valueSymbol, newVal);

        if(delta != 0) {
          const std::string statK = toLowerAscii(set.bonusStat);
          if(statK == "edge_blunt") {
            applyProtectionDeltaWrap(actor, PROT_EDGE,  delta);
            applyProtectionDeltaWrap(actor, PROT_BLUNT, delta);
            }
          else if(auto a = parseAttribute(set.bonusStat)) {
            actor.changeAttribute(*a, delta, false);
            }
          }

        if(equip && hasAmulet && rings >= 2 && !set.onceEffectFlag.empty() &&
           getFlag(env.symbolBridge, set.onceEffectFlag, 0) == 0) {
          setFlag(env.symbolBridge, set.onceEffectFlag, 1);
          spawnSimpleVfxAndSfx(actor, set.vfx, set.sfx);
          }
        }
      }
    }

  return true;
  }

void ItemEffectRuntime::pickHotkeyPotion(Npc& player, std::string_view group, const ContentRegistry& registry) {
  const std::string g = toLowerAscii(group);
  const bool isMana   = (g == "mana");
  const Attribute curA = isMana ? ATR_MANA : ATR_HITPOINTS;
  const Attribute maxA = isMana ? ATR_MANAMAX : ATR_HITPOINTSMAX;

  const int32_t cur = player.attribute(curA);
  const int32_t mx  = player.attribute(maxA);
  const int32_t missing = mx - cur;
  if(missing <= 0)
    return;

  const auto items = registry.hotkeyItems(g);
  const ItemArchetype* bestUnderOrEqual = nullptr;
  int32_t              bestUnderAmt     = -1;
  int32_t              bestUnderPrio    = std::numeric_limits<int32_t>::min();

  const ItemArchetype* smallestOver     = nullptr;
  int32_t              smallestOverAmt  = std::numeric_limits<int32_t>::max();
  int32_t              smallestOverPrio = std::numeric_limits<int32_t>::max();

  for(const ItemArchetype* arch : items) {
    if(arch == nullptr || arch->runtimeId == 0 || player.itemCount(arch->runtimeId) == 0)
      continue;
    int32_t restoreAmt = 0;
    bool    isFull     = false;
    for(const auto& eff : arch->effects.useEffects) {
      if(eff.type == "full_restore") {
        isFull = true;
        break;
        }
      if(eff.type == "restore") {
        if(auto a = parseAttribute(eff.stat); a && *a == curA)
          restoreAmt += std::max(0, eff.amount);
        }
      }
    const int32_t amt  = isFull ? std::numeric_limits<int32_t>::max() : restoreAmt;
    const int32_t prio = arch->effects.hotkeyPriority;

    if(amt > 0 && amt <= missing) {
      if(amt > bestUnderAmt || (amt == bestUnderAmt && prio > bestUnderPrio)) {
        bestUnderAmt     = amt;
        bestUnderPrio    = prio;
        bestUnderOrEqual = arch;
        }
      } else {
      if(amt < smallestOverAmt || (amt == smallestOverAmt && prio < smallestOverPrio)) {
        smallestOverAmt  = amt;
        smallestOverPrio = prio;
        smallestOver     = arch;
        }
      }
    }

  const ItemArchetype* chosen = bestUnderOrEqual != nullptr ? bestUnderOrEqual : smallestOver;
  if(chosen != nullptr)
    player.useItem(chosen->runtimeId, Item::NSLOT, false);
  }

const ItemArchetype* ItemEffectRuntime::pickBestHotkeyPotionArch(const Npc& pl, std::string_view group, bool mana,
                                                                 int32_t missing, const ContentRegistry& registry) {
  const auto items = registry.hotkeyItems(group);
  const ItemArchetype* bestUnder = nullptr;
  int32_t bestUnderAmt  = -1;
  int32_t bestUnderPrio = std::numeric_limits<int32_t>::min();
  const ItemArchetype* smallestOver = nullptr;
  int32_t smallestOverAmt  = std::numeric_limits<int32_t>::max();
  int32_t smallestOverPrio = std::numeric_limits<int32_t>::max();
  auto isAttrStat = [&](std::string_view stat) {
    const std::string k = toLowerAscii(stat);
    return mana ? (k == "mana" || k == "atr_mana") : (k == "hp" || k == "atr_hitpoints");
    };
  for(const auto* arch : items) {
    if(arch == nullptr || arch->runtimeId == 0 || pl.itemCount(arch->runtimeId) == 0)
      continue;
    int32_t amt = 0;
    bool full = false;
    for(const auto& eff : arch->effects.useEffects) {
      if(eff.type == "full_restore") { full = true; break; }
      if(eff.type == "restore" && isAttrStat(eff.stat))
        amt += std::max(0, eff.amount);
      }
    const int32_t effectiveAmt = full ? std::numeric_limits<int32_t>::max() : amt;
    const int32_t prio = arch->effects.hotkeyPriority;
    if(effectiveAmt > 0 && effectiveAmt <= missing) {
      if(effectiveAmt > bestUnderAmt || (effectiveAmt == bestUnderAmt && prio > bestUnderPrio)) {
        bestUnderAmt  = effectiveAmt;
        bestUnderPrio = prio;
        bestUnder     = arch;
        }
      } else if(effectiveAmt > 0) {
      if(effectiveAmt < smallestOverAmt || (effectiveAmt == smallestOverAmt && prio < smallestOverPrio)) {
        smallestOverAmt  = effectiveAmt;
        smallestOverPrio = prio;
        smallestOver     = arch;
        }
      }
    }
  return bestUnder != nullptr ? bestUnder : smallestOver;
  }

int32_t ItemEffectRuntime::openMap(Npc& player, const ContentRegistry& registry, const MapSink& sink) {
  const std::string worldName = toLowerAscii(player.world().name());
  const auto maps = registry.mapPresetItems();

  const ItemArchetype* fallbackMatch = nullptr;
  for(const ItemArchetype* arch : maps) {
    if(arch == nullptr || arch->runtimeId == 0 || player.itemCount(arch->runtimeId) == 0)
      continue;
    if(!arch->effects.mapPreset.has_value())
      continue;
    const auto& mp = *arch->effects.mapPreset;
    if(!mp.worldId.empty() && containsCi(worldName, mp.worldId)) {
      if(sink)
        return sink(player, *arch);
      return int32_t(arch->runtimeId);
      }
    if(mp.worldId.empty() && fallbackMatch == nullptr)
      fallbackMatch = arch;
    }

  if(fallbackMatch != nullptr) {
    if(sink)
      return sink(player, *fallbackMatch);
    return int32_t(fallbackMatch->runtimeId);
    }
  return 0;
  }

// --- SpellRuntime ---

void SpellRuntime::reset() {
  spellRecordCache.clear();
  }

SpellRecord SpellRuntime::buildSpellRecord(const SpellDef& def) {
  SpellRecord rec{};
  rec.time_per_mana                  = def.timePerMana;
  rec.damage_per_level               = def.damage;
  rec.damage_type                    = int32_t(def.effectiveDamageTypeMask());
  rec.spell_type                     = parseSpellType(def.spellType);
  rec.can_turn_during_invest         = def.canTurnDuringInvest ? 1 : 0;
  rec.can_change_target_during_invest = def.canChangeTargetDuringInvest ? 1 : 0;
  rec.is_multi_effect                = def.isMultiEffect ? 1 : 0;
  rec.target_collect_algo            = def.targetCollectAlgo;
  rec.target_collect_type            = def.targetCollectType;
  rec.target_collect_range           = int32_t(std::max(100.f, def.range));
  rec.target_collect_azi             = def.targetCollectAzi;
  rec.target_collect_elev            = def.targetCollectElev;
  return rec;
  }

const SpellRecord& SpellRuntime::spellDesc(int32_t spellId, const ContentRegistry* registry) {
  if(auto it = spellRecordCache.find(spellId); it != spellRecordCache.end())
    return it->second;
  if(registry != nullptr) {
    if(const auto* def = registry->findSpellByRuntimeId(spellId)) {
      auto [inserted, _] = spellRecordCache.emplace(spellId, buildSpellRecord(*def));
      return inserted->second;
      }
    }
  return emptyRecord;
  }

const VisualFx* SpellRuntime::spellVfx(int32_t spellId, const ContentRegistry* registry) {
  auto* gs = GameServices::tryInst();
  if(gs == nullptr || registry == nullptr)
    return nullptr;
  const auto* def = registry->findSpellByRuntimeId(spellId);
  if(def == nullptr)
    return nullptr;
  if(!def->vfx.empty()) {
    if(const VisualFx* fx = gs->loadVisualFx(def->vfx))
      return fx;
    }
  if(!def->name.empty()) {
    std::string fallback = "spellFX_" + def->name;
    if(const VisualFx* fx = gs->loadVisualFx(fallback))
      return fx;
    }
  return nullptr;
  }

PhysicalSpell SpellRuntime::physicalSpell(int32_t spellId, const ContentRegistry* registry) {
  if(registry == nullptr)
    return PhysicalSpell::None;
  const auto* def = registry->findSpellByRuntimeId(spellId);
  if(def == nullptr)
    return PhysicalSpell::None;
  const std::string key = toLowerAscii(def->id + " " + def->name + " " + def->vfx);
  if(key.find("windfist") != std::string::npos || key.find("stormfist") != std::string::npos)
    return PhysicalSpell::WindFist;
  if(key.find("whirlwind") != std::string::npos)
    return PhysicalSpell::Whirlwind;
  if(key.find("fireball") != std::string::npos)
    return PhysicalSpell::Fireball;
  if(key.find("icecube") != std::string::npos || key.find("iceblock") != std::string::npos)
    return PhysicalSpell::IceCube;
  return PhysicalSpell::None;
  }

int32_t SpellRuntime::directRuneManaCost(int32_t spellId, const ContentRegistry* registry,
                                         const ModHost* modHost) {
  if(registry == nullptr)
    return 0;
  const auto* def = registry->findSpellByRuntimeId(spellId);
  if(def == nullptr || def->disabled)
    return 0;
  if(modHost != nullptr && (modHost->hasSpellManaHook(def->id) || modHost->hasSpellExecuteHook(def->id)))
    return 0;
  if(parseSpellType(def->spellType) == SPELL_GOOD)
    return 0;
  if(def->damage <= 0)
    return 0;
  const uint32_t dmgMask = def->effectiveDamageTypeMask();
  if(dmgMask == 0u || (dmgMask & (1u << PROT_FLY)) != 0u)
    return 0;
  const bool explicitNonFocusAlgo =
      (def->targetCollectAlgo != TARGET_COLLECT_FOCUS_FALLBACK_NONE) &&
      (def->targetCollectAlgo != TARGET_COLLECT_NONE || def->targetCollectType != 0 ||
       def->targetMode == "aoe" || def->targetMode == "self");
  if(def->isMultiEffect || def->timePerMana != 0.f ||
     explicitNonFocusAlgo ||
     def->isCharge || !def->transformNpc.empty() || def->summon.has_value() ||
     def->paymentMode != "scroll_or_rune" || def->effectKind != "damage" ||
     def->preCastMode != "none" || !def->onExecuteScript.empty())
    return 0;

  const auto ps = physicalSpell(spellId, registry);
  if(ps == PhysicalSpell::WindFist || ps == PhysicalSpell::Whirlwind || ps == PhysicalSpell::IceCube)
    return 0;

  if(const VisualFx* vfx = spellVfx(spellId, registry)) {
    if(vfx->secsPerDamage > 0.f ||
       (vfx->emFXCollDyn != nullptr && (vfx->emFXCollDyn->emCheckCollision || vfx->emFXCollDyn->emFXCollDyn != nullptr)) ||
       (vfx->emFXCollStat != nullptr && vfx->emFXCollStat->emCheckCollision))
      return 0;
    }

  return def->costMana;
  }

std::string_view SpellRuntime::spellCastAnim(Npc&, Item& item, const ContentRegistry* registry) {
  if(registry != nullptr) {
    if(const auto* def = registry->findSpellByRuntimeId(item.spellId())) {
      if(!def->castAnim.empty())
        return def->castAnim;
      if(def->effectKind == "heal")      return "HEA";
      if(def->effectKind == "summon")    return "SUM";
      if(def->effectKind == "transform") return "TRF";
      }
    }
  return "FBT";
  }

CollideMask SpellRuntime::canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId,
                                                 const ContentRegistry* registry,
                                                 const IScriptSymbolBridge* bridge) {
  if(registry == nullptr)
    return COLL_APPLYDAMAGE;
  const auto* def = registry->findSpellByRuntimeId(spellId);
  if(def == nullptr)
    return COLL_APPLYDAMAGE;
  if(def->disabled)
    return COLL_DONOTHING;

  const auto& coll = def->collision;
  const uint32_t guild = npc.guild();

  if(coll.excludeCaster && shooter == &npc)
    return COLL_DONOTHING;
  if(!coll.allowDead && npc.isDead())
    return COLL_DONOTHING;
  if(!coll.allowUnconscious && npc.isUnconscious())
    return COLL_DONOTHING;
  if(coll.excludeImmortal && npc.isImmortal())
    return COLL_DONOTHING;

  // Caster exception guilds (e.g. GIL_DMT Seekers) bypass target-guild/distance/hp checks on default fire/magic.
  bool casterExempt = false;
  if(shooter != nullptr && !coll.casterExceptionGuilds.empty()) {
    const uint32_t sg = shooter->guild();
    for(uint32_t eg : coll.casterExceptionGuilds) {
      if(eg == sg) {
        if(guild == eg)
          return COLL_DONOTHING;
        if((spellId == 29 || spellId == 42) && npc.isPlayer())
          return COLL_APPLYHALVEDAMAGE;
        casterExempt = true;
        break;
        }
      }
    }

  if(coll.lightningWetProbe) {
    if(isScriptDownNpc(npc))
      return COLL_DONOTHING;
    (void)isWetNpc(npc);
    uint32_t m = uint32_t(COLL_DOEVERYTHING);
    if(coll.dontKill)
      m |= uint32_t(COLL_DONTKILL);
    return CollideMask(m);
    }

  if(coll.wetOrDownOnly && (isWetNpc(npc) || isScriptDownNpc(npc)))
    return COLL_DONOTHING;
  if((coll.downOnlyReject || (!coll.wetOrDownOnly && (spellId == 24 || spellId == 34 || spellId == 63))) &&
     isScriptDownNpc(npc))
    return COLL_DONOTHING;

  const bool gateGuard = isGateGuardNpc(npc);
  if(coll.skipGateGuards && gateGuard)
    return COLL_DONOTHING;

  const bool human = npc.world().rules().isHumanGuild(guild);
  if(coll.excludeNonHuman && !human)
    return COLL_DONOTHING;
  const bool undead = isUndeadNpc(npc, bridge);
  if(coll.requireUndead && !undead)
    return COLL_DONOTHING;
  if(coll.excludeUndead && undead)
    return COLL_DONOTHING;
  const bool evil = isEvilNpc(npc, bridge);
  if(coll.requireEvil && !evil)
    return COLL_DONOTHING;
  if(coll.excludeEvil && evil)
    return COLL_DONOTHING;
  const bool sturdy = isSturdyGuild(npc, bridge);
  if(coll.sturdyRejects && sturdy)
    return COLL_DONOTHING;

  const std::string_view sym = npc.world().npcSymbolName(&npc);
  const auto& npcHandle = npc.handlePtr();
  const int32_t realId = npcHandle ? npcHandle->aivar[43] : 0; // AIV_MM_REAL_ID
  const auto realIdMatches = [&](std::string_view symName) {
    if(bridge != nullptr) {
      if(auto v = bridge->getInt(symName))
        return realId == *v;
      }
    return false;
    };

  int32_t maxHpLimit = coll.maxTargetHpMax.value_or(0);
  if(maxHpLimit <= 0 && !coll.maxTargetHpMaxSymbol.empty()) {
    if(bridge != nullptr) {
      if(auto v = bridge->getInt(coll.maxTargetHpMaxSymbol))
        maxHpLimit = *v;
      }
    if(maxHpLimit <= 0)
      maxHpLimit = npc.world().rules().intSymbol(coll.maxTargetHpMaxSymbol, 0);
    }

  if(!casterExempt) {
    for(uint32_t exg : coll.excludeGuilds) {
      if(exg == guild)
        return COLL_DONOTHING;
      }

    if(!coll.excludeMonsterIds.empty()) {
      for(const auto& mId : coll.excludeMonsterIds) {
        if(realIdMatches(mId) || containsCi(sym, mId))
          return COLL_DONOTHING;
        }
      }

    if(coll.maxDistanceCm.has_value() && shooter != nullptr) {
      const float maxD = *coll.maxDistanceCm;
      if(bridge != nullptr) {
        const int32_t dist = int32_t(std::sqrt(npc.qDistTo(*shooter)));
        if(spellId == 86 ? (dist > int32_t(maxD)) : (dist >= int32_t(maxD)))
          return COLL_DONOTHING;
        } else {
        const float qDist = npc.qDistTo(*shooter);
        if(spellId == 86 ? (qDist > maxD * maxD) : (qDist >= maxD * maxD))
          return COLL_DONOTHING;
        }
      }

    if(maxHpLimit > 0 && npc.attribute(ATR_HITPOINTSMAX) > maxHpLimit) {
      if(!coll.overHpMaxHalfDamage)
        return COLL_DONOTHING;
      }
    }

  if(coll.mode == "humans_only" && !human)
    return COLL_DONOTHING;
  if(coll.mode == "undead_only" && !undead)
    return COLL_DONOTHING;
  if(coll.mode == "enemies_only" && shooter != nullptr && !npc.isEnemy(*shooter))
    return COLL_DONOTHING;

  uint32_t mask = coll.baseMask != 0u ? coll.baseMask : uint32_t(COLL_DOEVERYTHING);
  auto forceDamageOnly = [&]() {
    mask = (mask & ~uint32_t(COLL_DOEVERYTHING | COLL_APPLYVICTIMSTATE | COLL_APPLYHALVEDAMAGE | COLL_APPLYDOUBLEDAMAGE)) | uint32_t(COLL_APPLYDAMAGE);
    };
  auto applyHalfDamage = [&]() {
    mask = (mask & ~uint32_t(COLL_DOEVERYTHING | COLL_APPLYDAMAGE | COLL_APPLYDOUBLEDAMAGE)) | uint32_t(COLL_APPLYHALVEDAMAGE);
    };
  auto applyDoubleDamage = [&]() {
    mask = (mask & ~uint32_t(COLL_DOEVERYTHING | COLL_APPLYDAMAGE | COLL_APPLYHALVEDAMAGE)) | uint32_t(COLL_APPLYDOUBLEDAMAGE);
    };

  const bool isDragon = npc.world().rules().guildTraits().has(int64_t(guild), GuildTraits::Dragon) ||
                        guildMatchesSymbol(npc, bridge, "GIL_DRAGON", 47);
  const bool isTroll  = guildMatchesSymbol(npc, bridge, "GIL_TROLL", 45);
  const bool isFireCreature =
      guildMatchesSymbol(npc, bridge, "GIL_GARGOYLE", 52) ||
      guildMatchesSymbol(npc, bridge, "GIL_FIREGOLEM", 40) ||
      realIdMatches("ID_FIREWARAN") ||
      (bridge == nullptr && (containsCi(sym, "firewaran") || containsCi(sym, "firegolem") || containsCi(sym, "gargoyle")));
  const bool isHeatTarget =
      isFireCreature || realIdMatches("ID_DRAGON_FIRE") ||
      (bridge == nullptr && containsCi(sym, "dragon_fire"));
  const bool isColdTarget =
      guildMatchesSymbol(npc, bridge, "GIL_ICEGOLEM", 41) ||
      realIdMatches("ID_DRAGON_ICE") || realIdMatches("ID_ICEWOLF") ||
      (bridge == nullptr && (containsCi(sym, "dragon_ice") || containsCi(sym, "icewolf") || containsCi(sym, "icegolem")));

  bool maskLocked = false;
  if(coll.elementalModifier == "heat") {
    if(isHeatTarget) {
      applyHalfDamage();
      maskLocked = true;
      }
    else if(isColdTarget) {
      applyDoubleDamage();
      maskLocked = true;
      }
    }
  else if(coll.elementalModifier == "cold") {
    if(isColdTarget) {
      applyHalfDamage();
      maskLocked = true;
      }
    else if(isHeatTarget) {
      applyDoubleDamage();
      maskLocked = true;
      }
    }
  else if(coll.elementalModifier == "sturdy" && sturdy) {
    if(coll.sturdyRejects)
      return COLL_DONOTHING;
    if(coll.sturdyAppliesDamageOnly) {
      forceDamageOnly();
      maskLocked = true;
      }
    }

  if(!maskLocked && coll.dragonHalfDamage && coll.trollHalfDamage && coll.fireDoubleDamage) {
    if(isTroll || isDragon)
      applyHalfDamage();
    else if(isFireCreature)
      applyDoubleDamage();
    else
      forceDamageOnly();
    maskLocked = true;
    }

  if(!maskLocked) {
    if(coll.sturdyAppliesDamageOnly && sturdy)
      forceDamageOnly();

    if(coll.gateGuardDamageOnly && gateGuard)
      forceDamageOnly();
    if(coll.nonHumanDamageOnly && !human)
      forceDamageOnly();

    if(coll.undeadHalfDamage && undead)
      applyHalfDamage();
    if(coll.dragonHalfDamage && isDragon)
      applyHalfDamage();
    if(coll.trollHalfDamage && isTroll)
      applyHalfDamage();
    if(coll.nonHeroHalfDamage && !npc.isPlayer())
      applyHalfDamage();
    if(coll.overHpMaxHalfDamage && maxHpLimit > 0 && npc.attribute(ATR_HITPOINTSMAX) > maxHpLimit)
      applyHalfDamage();

    if(coll.fireDoubleDamage && isFireCreature)
      applyDoubleDamage();
    }

  if(coll.dontKill)
    mask |= uint32_t(COLL_DONTKILL);

  return CollideMask(mask);
  }

namespace {
thread_local std::unordered_set<const Npc*> gStockPrepayHandled;
} // namespace

int32_t SpellRuntime::evaluateMana(Npc& npc, Npc* target, int32_t manaInvested, bool release, const RpgEffectEnv& env) {
  if(release || manaInvested == 0)
    gStockPrepayHandled.erase(&npc);
  Item* active = npc.activeWeapon();
  if(active == nullptr || !active->isSpellOrRune())
    return SPL_SENDSTOP;
  if(env.registry == nullptr)
    return release ? SPL_SENDSTOP : SPL_SENDCAST;

  const int32_t spellId = active->spellId();
  const SpellDef* def = env.registry->findSpellByRuntimeId(spellId);
  if(def == nullptr)
    return SPL_SENDSTOP;
  if(def->disabled)
    return SPL_SENDSTOP;

  const bool isScroll = active->isSpell();

  // Optional Luau spell.mana hook (<= 0.25 ms read-only; zero overhead on unhooked spells).
  std::optional<int32_t> hookCostOverride;
  if(env.modHost != nullptr && env.modHost->hasSpellManaHook(def->id)) {
    RealWorldAdapter adapter(npc.world());
    wireEffectAdapter(adapter, npc, env);
    SpellManaHookInput in;
    in.caster           = npc.entityId();
    in.target           = target != nullptr ? target->entityId() : EntityId{};
    in.spellId          = spellId;
    in.spellCanonicalId = def->id;
    in.scriptFn         = def->onManaScript;
    in.manaInvested     = manaInvested;
    in.manaCost         = resolveManaCostForItem(*def, isScroll);
    in.spellLevel       = npc.handle().aivar[kAivSpellLevel];
    in.isScroll         = isScroll;
    in.targetSelected   = target != nullptr;
    in.release          = release;

    const auto res = env.modHost->evaluateSpellMana(adapter, in);
    if(res.handled) {
      if(res.nextLevel.has_value())
        npc.handle().aivar[kAivSpellLevel] = *res.nextLevel;
      if(res.hasStatus) {
        const int32_t hookCost = res.manaCost.value_or(in.manaCost);
        if(hookCost > 0 && (res.status == SPL_SENDCAST || res.status == SPL_NEXTLEVEL || res.status == SPL_RECEIVEINVEST))
          npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - hookCost);
        return res.status;
        }
      if(res.manaCost.has_value())
        hookCostOverride = std::max<int32_t>(0, *res.manaCost);
      }
    }

  if(release) {
    if(def->isCharge || def->paymentMode == "charge_step")
      return manaInvested > 0 ? SPL_SENDCAST : SPL_SENDSTOP;
    if(def->paymentMode == "scroll_or_drain" && !isScroll)
      return manaInvested > 0 ? SPL_SENDCAST : SPL_SENDSTOP;
    return SPL_SENDSTOP;
    }

  // Handle transform NPC setup on spell activation.
  if(!def->transformNpc.empty() && manaInvested == 0) {
    const size_t trfSym = npc.world().rules().findSymbolIndex(def->transformNpc);
    if(trfSym != size_t(-1))
      npc.setActiveSpellInfo(int32_t(trfSym));
    }

  // Charged multi-level spells (4 invest levels tracked in aivar[88]).
  if(def->isCharge || def->paymentMode == "charge_step") {
    const int32_t stepThreshold = resolveSpellStepCost(*def);
    const int32_t stepCost      = hookCostOverride.value_or(stepThreshold);
    const int32_t available     = npc.attribute(ATR_MANA);
    if(available < stepCost)
      return manaInvested == 0 ? SPL_SENDSTOP : SPL_DONTINVEST;
    auto& chargeLevel = npc.handle().aivar[kAivSpellLevel];
    if(manaInvested <= stepThreshold) {
      chargeLevel = 1;
      return SPL_STATUS_CANINVEST_NO_MANADEC;
      }
    for(int32_t level = 1; level <= 3; ++level) {
      if(chargeLevel <= level && manaInvested > level * stepThreshold) {
        if(stepCost > 0)
          npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - stepCost);
        chargeLevel = level + 1;
        return SPL_NEXTLEVEL;
        }
      }
    return (chargeLevel == 4 && manaInvested > 3 * stepThreshold) ? SPL_DONTINVEST : SPL_STATUS_CANINVEST_NO_MANADEC;
    }

  // Handle suck_energy scroll_or_rune pre-invest parity (G2 SPL_SUCKENERGY).
  if(def->preCastMode == "suck_energy" && (isScroll || def->paymentMode != "scroll_or_drain")) {
    if(manaInvested == 0)
      return SPL_RECEIVEINVEST;
    const int32_t available  = npc.attribute(ATR_MANA);
    const int32_t scrollCost = hookCostOverride.value_or(resolveManaCostForItem(*def, true));
    const int32_t runeCost   = hookCostOverride.value_or(resolveManaCostForItem(*def, false));
    if(isScroll && available >= scrollCost) {
      if(scrollCost > 0)
        npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - scrollCost);
      return SPL_SENDCAST;
      }
    if(available >= runeCost) {
      if(runeCost > 0)
        npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - runeCost);
      return SPL_SENDCAST;
      }
    return SPL_SENDSTOP;
    }

  // Continuous drain rune (or instant scroll).
  if(def->paymentMode == "scroll_or_drain" && !isScroll) {
    if(def->timePerMana <= 0.f) {
      const int32_t cost = hookCostOverride.value_or(resolveManaCostForItem(*def, false));
      if(npc.attribute(ATR_MANA) < cost)
        return SPL_SENDSTOP;
      if(cost > 0)
        npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - cost);
      return SPL_SENDCAST;
      }
    const int32_t req = (manaInvested == 0) ? hookCostOverride.value_or(resolveManaCostForItem(*def, false)) : 1;
    if(npc.attribute(ATR_MANA) < req)
      return manaInvested == 0 ? SPL_SENDSTOP : SPL_SENDCAST;
    npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - 1);
    if(def->preCastMode == "suck_energy" && target != nullptr && !target->isDown()) {
      const int32_t drain = std::max(1, def->damage);
      target->changeAttribute(ATR_HITPOINTS, -drain, false);
      npc.changeAttribute(ATR_HITPOINTS, drain, false);
      }
    return manaInvested == 0 ? SPL_NEXTLEVEL : SPL_RECEIVEINVEST;
    }

  // Standard single-pay rune or scroll (`scroll_or_rune`, `teleport`, etc.).
  const bool payRuneForSwarm = (def->preCastMode == "swarm_scroll_pay_rune");
  const int32_t cost = hookCostOverride.value_or(resolveManaCostForItem(*def, payRuneForSwarm ? false : isScroll));
  if(npc.attribute(ATR_MANA) < cost)
    return SPL_SENDSTOP;
  if(cost > 0)
    npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - cost);

  auto clearStandardPerceptions = [](Npc& n) {
    static constexpr PercType kClear[] = {
      PERC_ASSESSPLAYER, PERC_ASSESSENEMY, PERC_ASSESSBODY, PERC_ASSESSMAGIC, PERC_ASSESSDAMAGE, PERC_ASSESSMURDER,
      PERC_ASSESSTHEFT, PERC_ASSESSUSEMOB, PERC_ASSESSENTERROOM, PERC_ASSESSTHREAT, PERC_DRAWWEAPON,
      PERC_ASSESSFIGHTSOUND, PERC_ASSESSQUIETSOUND, PERC_ASSESSWARN, PERC_ASSESSTALK, PERC_MOVEMOB,
      PERC_ASSESSOTHERSDAMAGE, PERC_ASSESSSTOPMAGIC, PERC_ASSESSSURPRISE,
      };
    for(const auto p : kClear)
      n.setPerceptionDisable(p);
    };

  if(def->preCastMode == "charm_clear_aggro" && target != nullptr) {
    if(env.symbolBridge != nullptr) {
      const int32_t logRunning = env.symbolBridge->getInt("LOG_RUNNING").value_or(1);
      if(env.symbolBridge->getInt("MIS_IGNAZ_CHARM").value_or(0) == logRunning && target->handle().aivar[1] != 0)
        env.symbolBridge->setInt("CHARM_TEST", 1);
      }
    target->handle().aivar[1] = 0; // CRIME_NONE
    target->handle().aivar[0] = 0; // FIGHT_NONE
    const bool isG2 = (def->ownerMod == "base_gothic");
    const Attitude guildAtt = npc.world().rules().guildAttitude(*target, npc);
    if(guildAtt != ATT_HOSTILE && npc.world().rules().personAttitude(*target, npc) == ATT_HOSTILE)
      target->setTempAttitude(guildAtt);
    else if(!isG2)
      target->setTempAttitude(ATT_NEUTRAL);
    if(!isG2) {
      target->setTarget(nullptr);
      target->clearAiQueue();
      }
    }

  if((def->preCastMode == "sleep_prepay_state" || def->preCastMode == "inflate_prepay_state") && target != nullptr) {
    // Record that prepay evaluation already ran for this cast (whether it queued the state,
    // applied victim_status, or rejected an immune/swimming/out-of-range target).
    gStockPrepayHandled.insert(&npc);
    const int32_t g        = int32_t(target->guild());
    const bool    isHuman  = npc.world().guildTraits().has(target->guild(), GuildTraits::Human);
    const bool    isG2     = (def->ownerMod == "base_gothic");
    const bool    immuneG2 = isG2 && (g == 1 || g == 4 || g == 11); // GIL_PAL, GIL_KDF, GIL_DMT
    const float   dist     = (target->position() - npc.position()).length();
    if(!immuneG2 && dist <= 1000.f && target->handle().flags != NpcFlag::IMMORTAL && isHuman &&
       !target->isDown() && !target->hasState(BS_DIVE) && !target->hasState(BS_SWIM)) {
      const char* stateName = (def->preCastMode == "sleep_prepay_state") ? "ZS_MAGICSLEEP" : "ZS_INFLATE";
      if(const ScriptFn stateFn = isG2 ? npc.world().rules().findFunction(stateName) : ScriptFn(); stateFn.isValid()) {
        target->clearAiQueue();
        clearStandardPerceptions(*target);
        target->aiPush(AiQueue::aiStartState(stateFn, 0, &npc, nullptr, ""));
        } else if(!def->victimStatus.empty()) {
        applyStatusIfAllowed(target, &npc, def->victimStatus);
        }
      }
    }

  return SPL_SENDCAST;
  }

void SpellRuntime::executeCast(Npc& npc, Npc* target, Item& item, const RpgEffectEnv& env) {
  const bool handledByStockPrepay = (gStockPrepayHandled.erase(&npc) > 0);
  if(env.registry == nullptr)
    return;
  const int32_t spellId = item.spellId();
  const SpellDef* def = env.registry->findSpellByRuntimeId(spellId);
  if(def == nullptr || def->disabled)
    return;

  auto& wrld = npc.world();
  const bool isScroll = item.isSpell();
  const int32_t castLvl = std::max<int32_t>(1, npc.activeSpellLevel());

  // Charge-step spells defer the final step payment from evaluateMana/release to cast commit,
  // matching G2 Spell_Cast_* accounting (including AI casters that bypass invokeManaRelease).
  if(!env.manaAlreadyPaid && (def->isCharge || def->paymentMode == "charge_step") &&
     !(env.modHost != nullptr && env.modHost->hasSpellManaHook(def->id))) {
    const int32_t step = resolveSpellStepCost(*def);
    const int32_t spend = std::min(step, std::max<int32_t>(0, npc.attribute(ATR_MANA)));
    if(spend > 0)
      npc.handle().attribute[ATR_MANA] = std::max<int32_t>(0, npc.handle().attribute[ATR_MANA] - spend);
    }

  // Optional spell.execute Luau hook (<= 2.0 ms).
  if(env.modHost != nullptr && env.modHost->hasSpellExecuteHook(def->id)) {
    RealWorldAdapter adapter(wrld);
    wireEffectAdapter(adapter, npc, env);
    SpellExecuteHookInput in;
    in.caster           = npc.entityId();
    in.target           = target != nullptr ? target->entityId() : EntityId{};
    in.spellId          = spellId;
    in.spellCanonicalId = def->id;
    in.scriptFn         = def->onExecuteScript;
    in.manaInvested     = 0;
    in.spellLevel       = castLvl;
    in.isScroll         = isScroll;
    if(env.modHost->dispatchSpellExecute(adapter, in))
      return;
    }

  auto clearStandardPerceptions = [](Npc& n) {
    static constexpr PercType kClear[] = {
      PERC_ASSESSPLAYER, PERC_ASSESSENEMY, PERC_ASSESSBODY, PERC_ASSESSMAGIC, PERC_ASSESSDAMAGE, PERC_ASSESSMURDER,
      PERC_ASSESSTHEFT, PERC_ASSESSUSEMOB, PERC_ASSESSENTERROOM, PERC_ASSESSTHREAT, PERC_DRAWWEAPON,
      PERC_ASSESSFIGHTSOUND, PERC_ASSESSQUIETSOUND, PERC_ASSESSWARN, PERC_ASSESSTALK, PERC_MOVEMOB,
      PERC_ASSESSOTHERSDAMAGE, PERC_ASSESSSTOPMAGIC, PERC_ASSESSSURPRISE,
      };
    for(const auto p : kClear)
      n.setPerceptionDisable(p);
    };

  auto worldStemLower = [](std::string_view raw) {
    if(const size_t colon = raw.rfind(':'); colon != std::string_view::npos)
      raw.remove_prefix(colon + 1);
    if(const size_t slash = raw.find_last_of("/\\"); slash != std::string_view::npos)
      raw.remove_prefix(slash + 1);
    if(const size_t dot = raw.rfind('.'); dot != std::string_view::npos)
      raw = raw.substr(0, dot);
    std::string out = toLowerAscii(raw);
    if(out.ends_with("_zen"))
      out.resize(out.size() - 4);
    return out;
    };

  // Declarative spell effects matching G2 Spell_Cast_*.
  if(def->effectKind == "heal") {
    Npc* recipient = (def->targetMode == "target" && target != nullptr) ? target : &npc;
    const int32_t heal = def->healAmount > 0 ? def->healAmount : std::max(0, def->damage);
    if(heal > 0)
      recipient->changeAttribute(ATR_HITPOINTS, heal, false);
    }
  else if(def->effectKind == "summon" && def->summon.has_value()) {
    const auto& s = *def->summon;
    const std::string& archId = npc.isPlayer() ? (!s.heroNpc.empty() ? s.heroNpc : s.npcNpc)
                                               : (!s.npcNpc.empty()  ? s.npcNpc  : s.heroNpc);
    const size_t sym = wrld.rules().findSymbolIndex(archId);
    if(sym != size_t(-1)) {
      const Tempest::Vec3 basePos = npc.position();
      const uint32_t spawnCount = std::max<uint32_t>(1u, s.count);
      const float radius = std::clamp(s.radiusCm, 120.f, 600.f);
      for(uint32_t i = 0; i < spawnCount; ++i) {
        const float angle = (float(i) * 6.2831853f) / float(spawnCount);
        const Tempest::Vec3 at = basePos + Tempest::Vec3(std::cos(angle) * radius * 0.4f, 0.f, std::sin(angle) * radius * 0.4f);
        if(Npc* summoned = wrld.addNpc(sym, at)) {
          if(s.selectionOrder == "before") {
            summoned->handle().aivar[kAivSummonedByPc] = 1;
            if(npc.isPlayer())
              summoned->setTempAttitude(ATT_FRIENDLY);
            }
          else if(s.selectionOrder == "both") {
            summoned->handle().aivar[kAivSummonedByPc] = npc.isPlayer() ? 1 : 0;
            if(npc.isPlayer())
              summoned->setTempAttitude(ATT_FRIENDLY);
            }
          else {
            if(npc.isPlayer())
              summoned->handle().aivar[kAivSummonedByPc] = 1;
            }
          }
        }
      }
    }
  else if(def->effectKind == "transform" && !def->transformNpc.empty()) {
    const size_t trfSym = wrld.rules().findSymbolIndex(def->transformNpc);
    if(trfSym != size_t(-1))
      npc.setActiveSpellInfo(int32_t(trfSym));
    }
  else if(def->effectKind == "teleport" && !def->teleportWaypoint.empty()) {
    if(!def->worldId.empty() && !wrld.name().empty() &&
       worldStemLower(def->worldId) != worldStemLower(wrld.name())) {
      std::string msg = "Too far away.";
      if(env.symbolBridge != nullptr) {
        if(auto t = env.symbolBridge->getText("PRINT_TELEPORTTOOFARAWAY"); t && !t->empty())
          msg = std::move(*t);
        } else if(const auto* se = env.registry->findString("base_gothic:print_teleporttoofaraway")) {
        if(auto it = se->text.find("default"); it != se->text.end() && !it->second.empty())
          msg = it->second;
        else if(!se->text.empty() && !se->text.begin()->second.empty())
          msg = se->text.begin()->second;
        }
      if(env.printScreenHandler)
        env.printScreenHandler(msg, -1, 15, "FONT_OLD_10_WHITE.TGA", 2);
      else
        GameHost::inst().emitPrint(msg);
      }
    if(const WayPoint* wp = wrld.findPoint(def->teleportWaypoint, true)) {
      npc.setPosition(wp->position());
      npc.clearAiQueue();
      }
    if(!npc.bodyVisual().empty())
      npc.aiPush(AiQueue::aiPlayAnim("T_HEASHOOT_2_STAND"));
    }
  else if(def->effectKind == "light") {
    const std::string& preset = !def->lightPreset.empty() ? def->lightPreset : def->vfx;
    if(!preset.empty()) {
      if(auto* gs = GameServices::tryInst()) {
        if(const VisualFx* fx = gs->loadVisualFx(preset))
          npc.startEffect(npc, *fx);
        }
      }
    }
  else if(def->effectKind == "fear") {
    const std::string statusId = !def->victimStatus.empty()
                                   ? def->victimStatus
                                   : (!def->applyStatus.empty() ? def->applyStatus : std::string("base_gothic:magic_flee"));
    const bool useStockFlee = (def->ownerMod == "base_gothic") &&
                              (def->victimStatus.empty() || def->victimStatus == "base_gothic:magic_flee");
    const bool isAoEFear = useStockFlee || def->targetMode == "aoe" || def->targetMode == "area";
    const ScriptFn fleeFn = useStockFlee ? wrld.rules().findFunction("ZS_MAGICFLEE") : ScriptFn();
    if(isAoEFear) {
      bool hitTarget = false;
      wrld.detectNpc(npc.position(), 1000.f, [&](Npc& other) {
        if(&other == &npc || other.isDown() || other.handle().flags == NpcFlag::IMMORTAL)
          return;
        if(&other == target)
          hitTarget = true;
        if(fleeFn.isValid())
          other.aiPush(AiQueue::aiStartState(fleeFn, 1, &npc, nullptr, ""));
        else
          applyStatusIfAllowed(&other, &npc, statusId);
        });
      if(target != nullptr && !hitTarget && !target->isDown() && target->handle().flags != NpcFlag::IMMORTAL) {
        if(fleeFn.isValid())
          target->aiPush(AiQueue::aiStartState(fleeFn, 1, &npc, nullptr, ""));
        else
          applyStatusIfAllowed(target, &npc, statusId);
        }
      } else if(target != nullptr && !target->isDown() && target->handle().flags != NpcFlag::IMMORTAL) {
      applyStatusIfAllowed(target, &npc, statusId);
      }
    }
  else if(def->effectKind == "shrink" || (def->ownerMod == "base_gothic" && def->victimStatus == "base_gothic:magic_shrink")) {
    if(target != nullptr) {
      const bool isMonster = wrld.guildTraits().has(target->guild(), GuildTraits::Monster);
      const bool undead    = wrld.guildTraits().has(target->guild(), GuildTraits::Undead);
      if(target->handle().aivar[42] == 0 && isMonster && !undead &&
         target->handle().flags != NpcFlag::IMMORTAL) {
        const ScriptFn shrinkFn = (def->ownerMod == "base_gothic") ? wrld.rules().findFunction("ZS_MAGICSHRINK") : ScriptFn();
        if(shrinkFn.isValid()) {
          target->clearAiQueue();
          clearStandardPerceptions(*target);
          target->aiPush(AiQueue::aiStartState(shrinkFn, 0, &npc, nullptr, ""));
          } else if(!def->victimStatus.empty()) {
          applyStatusIfAllowed(target, &npc, def->victimStatus);
          }
        }
      }
    }
  else if(def->effectKind == "status") {
    if(!def->applyStatus.empty()) {
      Npc* statusTarget = (def->targetMode == "self") ? &npc : target;
      if(statusTarget != nullptr)
        applyStatusIfAllowed(statusTarget, &npc, def->applyStatus);
      }
    if(!def->victimStatus.empty() && !item.isSpellShoot() && target != nullptr) {
      const bool isPrepayMode = (def->preCastMode == "sleep_prepay_state" || def->preCastMode == "inflate_prepay_state");
      const bool prepayDown = isPrepayMode && target->isDown();
      const bool prepayAlreadyEvaluated =
          handledByStockPrepay || (env.manaAlreadyPaid && isPrepayMode && def->ownerMod == "base_gothic");
      if(!prepayDown && !prepayAlreadyEvaluated)
        applyStatusIfAllowed(target, &npc, def->victimStatus);
      }
    }

  // Generic apply_status / victim_status for non-projectile spells (or self-buffs on any spell).
  const bool handledByShrinkBranch = (def->effectKind == "shrink") ||
                                     (def->ownerMod == "base_gothic" && def->victimStatus == "base_gothic:magic_shrink");
  if(def->effectKind != "fear" && def->effectKind != "status" && !handledByShrinkBranch) {
    if(!def->applyStatus.empty()) {
      Npc* statusTarget = (def->targetMode == "self") ? &npc : target;
      if(statusTarget != nullptr)
        applyStatusIfAllowed(statusTarget, &npc, def->applyStatus);
      }
    if(!def->victimStatus.empty() && !item.isSpellShoot() && target != nullptr)
      applyStatusIfAllowed(target, &npc, def->victimStatus);
    }

  // Track AIV_SELECTSPELL (aivar[20]) matching G2 Spell_Cast_* (skip when caller already accounted for stock cast).
  if(!env.manaAlreadyPaid && def->effectKind != "heal" && def->effectKind != "teleport" && def->effectKind != "transform")
    ++npc.handle().aivar[20];
  }

} // namespace modkit
