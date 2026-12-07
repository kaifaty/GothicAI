#include "gamescript.h"

#include "graphics/visualfx.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace {
struct StockSpellAdmission {
  int spell;
  std::string_view invested, cost, transformTo = {};
  SpellCode denied = SPL_SENDSTOP;
  bool charge = false;
  };
// Transforms also spend mana and publish their target form at admission.
constexpr StockSpellAdmission stockSpellAdmissions[] = {
  { 0, "SPELL_LOGIC_PALLIGHT.MANAINVESTED", "SPL_COST_PALLIGHT"},
  { 1, "SPELL_LOGIC_PALLIGHTHEAL.MANAINVESTED", "SPL_COST_PALLIGHTHEAL"},
  { 2, "SPELL_LOGIC_PALHOLYBOLT.MANAINVESTED", "SPL_COST_PALHOLYBOLT"},
  { 3, "SPELL_LOGIC_PALMEDIUMHEAL.MANAINVESTED", "SPL_COST_PALMEDIUMHEAL"},
  { 4, "SPELL_LOGIC_PALREPELEVIL.MANAINVESTED", "SPL_COST_PALREPELEVIL"},
  { 5, "SPELL_LOGIC_PALFULLHEAL.MANAINVESTED", "SPL_COST_PALFULLHEAL"},
  { 6, "SPELL_LOGIC_PALDESTROYEVIL.MANAINVESTED", "SPL_COST_PALDESTROYEVIL"},
  { 7, "SPELL_LOGIC_PALTELEPORTSECRET.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  { 8, "SPELL_LOGIC_TELEPORTSEAPORT.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  { 9, "SPELL_LOGIC_TELEPORTMONASTERY.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {10, "SPELL_LOGIC_TELEPORTFARM.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {11, "SPELL_LOGIC_TELEPORTXARDAS.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {12, "SPELL_LOGIC_TELEPORTPASSNW.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {13, "SPELL_LOGIC_TELEPORTPASSOW.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {14, "SPELL_LOGIC_TELEPORTOC.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {15, "SPELL_LOGIC_TELEPORTOWDEMONTOWER.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {16, "SPELL_LOGIC_TELEPORTTAVERNE.MANAINVESTED", "SPL_COST_TELEPORT", {}, SPL_NEXTLEVEL},
  {18, "SPELL_LOGIC_LIGHT.MANAINVESTED", "SPL_COST_LIGHT"},
  {19, "SPELL_LOGIC_FIREBOLT.MANAINVESTED", "SPL_COST_FIREBOLT"},
  {20, "SPELL_LOGIC_ICEBOLT.MANAINVESTED", "SPL_COST_ICEBOLT"},
  {21, "SPELL_LOGIC_LIGHTHEAL.MANAINVESTED", "SPL_COST_LIGHTHEAL"},
  {22, "SPELL_LOGIC_SUMMONGOBLINSKELETON.MANAINVESTED", "SPL_COST_SUMMONGOBLINSKELETON"},
  {23, "SPELL_LOGIC_INSTANTFIREBALL.MANAINVESTED", "SPL_COST_INSTANTFIREBALL"},
  {24, "SPELL_LOGIC_ZAP.MANAINVESTED", "SPL_COST_ZAP"},
  {25, "SPELL_LOGIC_SUMMONWOLF.MANAINVESTED", "SPL_COST_SUMMONWOLF"},
  {26, "SPELL_LOGIC_WINDFIST.MANAINVESTED", "STEP_WINDFIST", {}, SPL_DONTINVEST, true},
  {28, "SPELL_LOGIC_MEDIUMHEAL.MANAINVESTED", "SPL_COST_MEDIUMHEAL"},
  {29, "SPELL_LOGIC_LIGHTNINGFLASH.MANAINVESTED", "SPL_COST_LIGHTNINGFLASH"},
  {30, "SPELL_LOGIC_CHARGEFIREBALL.MANAINVESTED", "STEP_CHARGEFIREBALL", {}, SPL_DONTINVEST, true},
  {31, "SPELL_LOGIC_SUMMONSKELETON.MANAINVESTED", "SPL_COST_SUMMONSKELETON"},
  {32, "SPELL_LOGIC_FEAR.MANAINVESTED", "SPL_COST_FEAR"},
  {33, "SPELL_LOGIC_ICECUBE.MANAINVESTED", "SPL_COST_ICECUBE"},
  {34, "SPELL_LOGIC_CHARGEZAP.MANAINVESTED", "STEP_CHARGEZAP", {}, SPL_DONTINVEST, true},
  {35, "SPELL_LOGIC_SUMMONGOLEM.MANAINVESTED", "SPL_COST_SUMMONGOLEM"},
  {36, "SPELL_LOGIC_DESTROYUNDEAD.MANAINVESTED", "SPL_COST_DESTROYUNDEAD"},
  {37, "SPELL_LOGIC_PYROKINESIS.MANAINVESTED", "STEP_FIRESTORM", {}, SPL_DONTINVEST, true},
  {38, "SPELL_LOGIC_FIRESTORM.MANAINVESTED", "SPL_COST_INSTANTFIRESTORM"},
  {39, "SPELL_LOGIC_ICEWAVE.MANAINVESTED", "SPL_COST_ICEWAVE"},
  {40, "SPELL_LOGIC_SUMMONDEMON.MANAINVESTED", "SPL_COST_SUMMONDEMON"},
  {41, "SPELL_LOGIC_FULLHEAL.MANAINVESTED", "SPL_COST_FULLHEAL"},
  {42, "SPELL_LOGIC_FIRERAIN.MANAINVESTED", "SPL_COST_FIRERAIN"},
  {43, "SPELL_LOGIC_BREATHOFDEATH.MANAINVESTED", "SPL_COST_BREATHOFDEATH"},
  {44, "SPELL_LOGIC_MASSDEATH.MANAINVESTED", "SPL_COST_MASSDEATH"},
  {45, "SPELL_LOGIC_ARMYOFDARKNESS.MANAINVESTED", "SPL_COST_ARMYOFDARKNESS"},
  {47, "SPELL_LOGIC_TRFSHEEP.MANAINVESTED", "SPL_COST_TRFSHEEP", "SHEEP"},
  {48, "SPELL_LOGIC_TRFSCAVENGER.MANAINVESTED", "SPL_COST_TRFSCAVENGER", "SCAVENGER"},
  {49, "SPELL_LOGIC_TRFGIANTRAT.MANAINVESTED", "SPL_COST_TRFGIANTRAT", "GIANT_RAT"},
  {50, "SPELL_LOGIC_TRFGIANTBUG.MANAINVESTED", "SPL_COST_TRFGIANTBUG", "GIANT_BUG"},
  {51, "SPELL_LOGIC_TRFWOLF.MANAINVESTED", "SPL_COST_TRFWOLF", "WOLF"},
  {52, "SPELL_LOGIC_TRFWARAN.MANAINVESTED", "SPL_COST_TRFWARAN", "WARAN"},
  {53, "SPELL_LOGIC_TRFSNAPPER.MANAINVESTED", "SPL_COST_TRFSNAPPER", "SNAPPER"},
  {54, "SPELL_LOGIC_TRFWARG.MANAINVESTED", "SPL_COST_TRFWARG", "WARG"},
  {55, "SPELL_LOGIC_TRFFIREWARAN.MANAINVESTED", "SPL_COST_TRFFIREWARAN", "FIREWARAN"},
  {56, "SPELL_LOGIC_TRFLURKER.MANAINVESTED", "SPL_COST_TRFLURKER", "LURKER"},
  {57, "SPELL_LOGIC_TRFSHADOWBEAST.MANAINVESTED", "SPL_COST_TRFSHADOWBEAST", "SHADOWBEAST"},
  {58, "SPELL_LOGIC_TRFDRAGONSNAPPER.MANAINVESTED", "SPL_COST_TRFDRAGONSNAPPER", "DRAGONSNAPPER"},
  {60, "SPELL_LOGIC_MASTEROFDISASTER.MANAINVESTED", "SPL_COST_MASTEROFDISASTER"},
  {61, "SPELL_LOGIC_DEATHBOLT.MANAINVESTED", "SPL_COST_DEATHBOLT"},
  {62, "SPELL_LOGIC_DEATHBALL.MANAINVESTED", "SPL_COST_DEATHBALL"},
  {63, "SPELL_LOGIC_CONCUSSIONBOLT.MANAINVESTED", "SPL_COST_CONCUSSIONBOLT"},
  {70, "SPELL_LOGIC_THUNDERSTORM.MANAINVESTED", "SPL_COST_THUNDERSTORM"},
  {71, "SPELL_LOGIC_WHIRLWIND.MANAINVESTED", "SPL_COST_WHIRLWIND"},
  {72, "SPELL_LOGIC_WATERFIST.MANAINVESTED", "SPL_COST_WATERFIST"},
  {73, "SPELL_LOGIC_ICELANCE.MANAINVESTED", "SPL_COST_ICELANCE"},
  {75, "SPELL_LOGIC_GEYSER.MANAINVESTED", "SPL_COST_GEYSER"},
  {82, "SPELL_LOGIC_GREENTENTACLE.MANAINVESTED", "SPL_COST_GREENTENTACLE"},
  {84, "SPELL_LOGIC_SUMMONGUARDIAN.MANAINVESTED", "SPL_COST_SUMMONGUARDIAN"},
  {85, "SPELL_LOGIC_ENERGYBALL.MANAINVESTED", "SPL_COST_ENERGYBALL"},
  {87, "SPELL_LOGIC_SKULL.MANAINVESTED", "SPL_COST_SKULL"},
  {88, "SPELL_LOGIC_SUMMONZOMBIE.MANAINVESTED", "SPL_COST_SUMMONZOMBIE"},
  {89, "SPELL_LOGIC_SUMMONMUD.MANAINVESTED", "SPL_COST_SUMMONMUD"},
  };

enum class StockSpellSelection { After, Before, Both };
enum class StockSpellPayment { ScrollOrRune, ChargeStep, ScrollOrDrain };
struct StockSpellSummon {
  std::string_view forHero, forNpc;
  int32_t count = 1;
  float lifeTime = 500.f;
  StockSpellSelection selection = StockSpellSelection::After;
  };
struct StockSpellCast {
  std::string_view function, cost = {}, levelParameter = {};
  StockSpellSummon summon = {};
  StockSpellPayment payment = StockSpellPayment::ScrollOrRune;
  };
// Stock spell accounting and the summoned instances used by the ordinary world spawn call.
constexpr StockSpellCast stockSpellCasts[] = {
  {"SPELL_CAST_ARMYOFDARKNESS",   "SPL_COST_ARMYOFDARKNESS", "SPELL_CAST_ARMYOFDARKNESS.SPELLLEVEL",
   {"SUMMONED_SKELETON","SKELETON",6,800.f}},
  {"SPELL_CAST_BREATHOFDEATH",    "SPL_COST_BREATHOFDEATH", "SPELL_CAST_BREATHOFDEATH.SPELLLEVEL"},
  {"SPELL_CAST_CHARGEFIREBALL",   "STEP_CHARGEFIREBALL", "SPELL_CAST_CHARGEFIREBALL.SPELLLEVEL", {}, StockSpellPayment::ChargeStep},
  {"SPELL_CAST_CHARGEZAP",        "STEP_CHARGEZAP", "SPELL_CAST_CHARGEZAP.SPELLLEVEL", {}, StockSpellPayment::ChargeStep},
  {"SPELL_CAST_CHARM",            "SPL_COST_CHARM"},
  {"SPELL_CAST_CONCUSSIONBOLT",   "SPL_COST_CONCUSSIONBOLT"},
  {"SPELL_CAST_DEATHBALL",        "SPL_COST_DEATHBALL"},
  {"SPELL_CAST_DEATHBOLT",        "SPL_COST_DEATHBOLT"},
  {"SPELL_CAST_DESTROYUNDEAD",    "SPL_COST_DESTROYUNDEAD"},
  {"SPELL_CAST_ENERGYBALL",       "SPL_COST_ENERGYBALL"},
  {"SPELL_CAST_FEAR",             "SPL_COST_FEAR"},
  {"SPELL_CAST_FIREBOLT",         "SPL_COST_FIREBOLT"},
  {"SPELL_CAST_FIRERAIN",         "SPL_COST_FIRERAIN"},
  {"SPELL_CAST_FIRESTORM",        "SPL_COST_INSTANTFIRESTORM"},
  {"SPELL_CAST_GEYSER",           "SPL_COST_GEYSER"},
  {"SPELL_CAST_GREENTENTACLE",    "SPL_COST_GREENTENTACLE"},
  {"SPELL_CAST_ICEBOLT",          "SPL_COST_ICEBOLT"},
  {"SPELL_CAST_ICECUBE",          "SPL_COST_ICECUBE"},
  {"SPELL_CAST_ICELANCE",         "SPL_COST_ICELANCE"},
  {"SPELL_CAST_ICEWAVE",          "SPL_COST_ICEWAVE"},
  {"SPELL_CAST_INFLATE"},
  {"SPELL_CAST_INSTANTFIREBALL",  "SPL_COST_INSTANTFIREBALL"},
  {"SPELL_CAST_LIGHTNINGFLASH",   "SPL_COST_LIGHTNINGFLASH"},
  {"SPELL_CAST_PALLIGHT",         "SPL_COST_PALLIGHT"},
  {"SPELL_CAST_LIGHT",            "SPL_COST_LIGHT"},
  {"SPELL_CAST_MASSDEATH",        "SPL_COST_MASSDEATH"},
  {"SPELL_CAST_MASTEROFDISASTER", "SPL_COST_MASTEROFDISASTER"},
  {"SPELL_CAST_PALDESTROYEVIL",   "SPL_COST_PALDESTROYEVIL"},
  {"SPELL_CAST_PALHOLYBOLT",      "SPL_COST_PALHOLYBOLT"},
  {"SPELL_CAST_PALREPELEVIL",     "SPL_COST_PALREPELEVIL"},
  {"SPELL_CAST_PYROKINESIS",      "STEP_FIRESTORM", "SPELL_CAST_PYROKINESIS.SPELLLEVEL", {}, StockSpellPayment::ChargeStep},
  {"SPELL_CAST_SKULL",            {}, {}, {}, StockSpellPayment::ScrollOrDrain},
  {"SPELL_CAST_SLEEP"},
  {"SPELL_CAST_SUCKENERGY",       "SPL_COST_SUCKENERGY"},
  {"SPELL_CAST_SUMMONDEMON",      "SPL_COST_SUMMONDEMON", {}, {"SUMMONED_DEMON","DEMON",1,1000.f}},
  {"SPELL_CAST_SUMMONGOBLINSKELETON", "SPL_COST_SUMMONGOBLINSKELETON", {}, {"SUMMONED_GOBBO_SKELETON","GOBBO_SKELETON"}},
  {"SPELL_CAST_SUMMONGOLEM",      "SPL_COST_SUMMONGOLEM", {}, {"SUMMONED_GOLEM","STONEGOLEM"}},
  {"SPELL_CAST_SUMMONGUARDIAN",   "SPL_COST_SUMMONGUARDIAN", {}, {"SUMMONED_GUARDIAN","STONEGUARDIAN",1,500.f,StockSpellSelection::Both}},
  {"SPELL_CAST_SUMMONMUD",        "SPL_COST_SUMMONMUD", {}, {"SUMMONED_MUD","UNDEAD_MUD",1,1000.f}},
  {"SPELL_CAST_SUMMONSKELETON",   "SPL_COST_SUMMONSKELETON", {}, {"SUMMONED_SKELETON","SKELETON",1,500.f,StockSpellSelection::Before}},
  {"SPELL_CAST_SUMMONWOLF",       "SPL_COST_SUMMONWOLF", {}, {"SUMMONED_WOLF","WOLF"}},
  {"SPELL_CAST_SUMMONZOMBIE",     "SPL_COST_SUMMONZOMBIE", {}, {"SUMMONED_ZOMBIE","ZOMBIE01"}},
  {"SPELL_CAST_SWARM"},
  {"SPELL_CAST_THUNDERSTORM",     "SPL_COST_THUNDERSTORM"},
  {"SPELL_CAST_WATERFIST",        "SPL_COST_WATERFIST"},
  {"SPELL_CAST_WHIRLWIND",        "SPL_COST_WHIRLWIND"},
  {"SPELL_CAST_WINDFIST",         "STEP_WINDFIST", "SPELL_CAST_WINDFIST.SPELLLEVEL", {}, StockSpellPayment::ChargeStep},
  {"SPELL_CAST_ZAP",              "SPL_COST_ZAP", "SPELL_CAST_ZAP.SPELLLEVEL"},
  };
}

int32_t GameScript::directRuneManaCost(int32_t spellId) {
  if(disabledSpellRuntimeIds.contains(spellId) ||
     spellId<0 || size_t(spellId)>=spellFxInstanceNames.size() || hasScriptedMagicState(spellId))
    return 0;
  const auto phys = physicalSpell(spellId);
  if(phys==PhysicalSpell::WindFist || phys==PhysicalSpell::Whirlwind || phys==PhysicalSpell::IceCube)
    return 0;
  const auto& spl = spellDesc(spellId);
  if(spl.spell_type==SpellCategory::SPELL_GOOD || spl.damage_per_level<=0 || spl.damage_type==0 ||
     (spl.damage_type&(1<<DamageType::FLY))!=0 || spl.is_multi_effect!=0 || spl.time_per_mana!=0.f ||
     spl.target_collect_algo!=TargetCollect::TARGET_COLLECT_FOCUS_FALLBACK_NONE)
    return 0;
  if(const auto* vfx = spellVfx(spellId)) {
    if(vfx->secsPerDamage>0.f ||
       (vfx->emFXCollDyn!=nullptr && (vfx->emFXCollDyn->emCheckCollision || vfx->emFXCollDyn->emFXCollDyn!=nullptr)) ||
       (vfx->emFXCollStat!=nullptr && vfx->emFXCollStat->emCheckCollision))
      return 0;
    }
  const auto rule = std::ranges::find(stockSpellAdmissions,spellId,&StockSpellAdmission::spell);
  if(rule==std::end(stockSpellAdmissions) || rule->charge || !rule->transformTo.empty() || rule->denied!=SPL_SENDSTOP)
    return 0;
  std::string fn = "SPELL_CAST_";
  const auto& tag = spellFxInstanceNames.at(uint16_t(spellId));
  fn.reserve(fn.size()+tag.size());
  for(char c : tag)
    fn.push_back(char(std::toupper(static_cast<unsigned char>(c))));
  const auto cast = std::ranges::find(stockSpellCasts,std::string_view(fn),&StockSpellCast::function);
  if(cast==std::end(stockSpellCasts) || !cast->summon.forHero.empty() ||
     cast->payment!=StockSpellPayment::ScrollOrRune || cast->cost.empty())
    return 0;
  const int32_t cost = stockSpellManaCost(spellId, rule->cost);
  return cost>0 ? cost : 0;
  }

std::optional<int> GameScript::runStockSpellMana(Npc& caster, int mana) {
  const auto* active=caster.activeWeapon();
  if(active==nullptr || !active->isSpellOrRune())
    return {};

  if(const auto special=runSpecialSpellMana(caster,active->spellId(),mana))
    return special;

  const auto rule=std::ranges::find(stockSpellAdmissions,active->spellId(),&StockSpellAdmission::spell);
  if(rule==std::end(stockSpellAdmissions))
    return {};

  const auto self=std::static_pointer_cast<daedalus::INpc>(caster.handlePtr());
  setItemRuntimeInt("SPELL_PROCESSMANA.MANAINVESTED",mana);
  // This external also publishes the active item on its stock instance symbol.
  setItemRuntimeInt("SPELL_PROCESSMANA.ACTIVESPELL",npc_getactivespell(self));
  setItemRuntimeInt(rule->invested,mana);

  const auto available=self->attribute[ATR_MANA];
  if(rule->charge) {
    const auto step=stockSpellManaCost(active->spellId(), rule->cost);
    if(available<step)
      return rule->denied;

    auto& chargeLevel=self->aivar[88]; // Stock charge level shared by the four spells.
    if(mana<=step) {
      chargeLevel=1;
      return SPL_STATUS_CANINVEST_NO_MANADEC;
      }
    for(int32_t level=1; level<=3; ++level) {
      if(chargeLevel<=level && mana>level*step) {
        self->attribute[ATR_MANA]=std::max(0,available-step);
        chargeLevel=level+1;
        return SPL_NEXTLEVEL;
        }
      }
    return chargeLevel==4 && mana>3*step ? rule->denied : SPL_STATUS_CANINVEST_NO_MANADEC;
    }

  const auto scroll=npc_getactivespellisscroll(self);
  const auto scrollCost=itemRuntimeInt("SPL_COST_SCROLL");
  const auto runeCost=stockSpellManaCost(active->spellId(), rule->cost);
  if(!((scroll && available>=scrollCost) || available>=runeCost))
    return rule->denied;
  if(!rule->transformTo.empty()) {
    // Stock debits the full transform cost even when the scroll threshold allowed entry.
    self->attribute[ATR_MANA]-=runeCost;
    npc_setactivespellinfo(self,int32_t(storyNpcId(rule->transformTo).value()));
    }
  return SPL_SENDCAST;
  }

bool GameScript::runStockSpellCast(Npc& caster, std::string_view function, int32_t level, int32_t spellId) {
  const auto self=std::static_pointer_cast<daedalus::INpc>(caster.handlePtr());
  const int32_t activeSpellId = (spellId >= 0)
    ? spellId
    : ((caster.activeWeapon() != nullptr && caster.activeWeapon()->isSpellOrRune())
         ? caster.activeWeapon()->spellId()
         : -1);
  auto& mana=self->attribute[ATR_MANA];
  auto& selection=self->aivar[20]; // AIV_SELECTSPELL
  if(function=="SPELL_CAST_HEAL" || function=="SPELL_CAST_PALHEAL") {
    struct Heal { std::string_view spell, cost, amount; };
    static constexpr Heal mage[] = {
      {"SPL_LIGHTHEAL", "SPL_COST_LIGHTHEAL", "SPL_HEAL_LIGHTHEAL"},
      {"SPL_MEDIUMHEAL","SPL_COST_MEDIUMHEAL","SPL_HEAL_MEDIUMHEAL"},
      {"SPL_FULLHEAL",  "SPL_COST_FULLHEAL",  "SPL_HEAL_FULLHEAL"},
      };
    static constexpr Heal paladin[] = {
      {"SPL_PALLIGHTHEAL", "SPL_COST_PALLIGHTHEAL", "SPL_HEAL_PALLIGHTHEAL"},
      {"SPL_PALMEDIUMHEAL","SPL_COST_PALMEDIUMHEAL","SPL_HEAL_PALMEDIUMHEAL"},
      {"SPL_PALFULLHEAL",  "SPL_COST_PALFULLHEAL",  "SPL_HEAL_PALFULLHEAL"},
      };
    for(const auto& heal : function=="SPELL_CAST_PALHEAL" ? paladin : mage) {
      // Each stock test queries the active spell, publishing its item instance.
      if(npc_getactivespell(self)!=itemRuntimeInt(heal.spell))
        continue;
      mana -= npc_getactivespellisscroll(self)
                ? itemRuntimeInt("SPL_COST_SCROLL")
                : stockSpellManaCost(activeSpellId, heal.cost);
      npc_changeattribute(self,ATR_HITPOINTS,itemRuntimeInt(heal.amount));
      return true;
      }
    ++selection;
    return true;
    }

  const auto cast=std::ranges::find(stockSpellCasts,function,&StockSpellCast::function);
  if(cast==std::end(stockSpellCasts))
    return runStockTeleportCast(self,function);
  if(!cast->levelParameter.empty())
    setItemRuntimeInt(cast->levelParameter,level);
  if(function=="SPELL_CAST_FEAR")
    ai_setnpcstostate(self,int(findFunction("ZS_MAGICFLEE").ptr),1000);
  if(cast->payment==StockSpellPayment::ChargeStep) {
    mana-=stockSpellManaCost(activeSpellId, cast->cost);
    if(mana<0)
      mana=0;
    }
  else if(cast->payment==StockSpellPayment::ScrollOrDrain) {
    mana=npc_getactivespellisscroll(self) ? mana-itemRuntimeInt("SPL_COST_SCROLL") : 0;
    }
  else if(!cast->cost.empty()) {
    mana -= npc_getactivespellisscroll(self)
              ? itemRuntimeInt("SPL_COST_SCROLL")
              : stockSpellManaCost(activeSpellId, cast->cost);
    }
  const auto& summon = cast->summon;
  if(!summon.forHero.empty()) {
    if(summon.selection!=StockSpellSelection::After)
      ++selection;
    const auto instance = storyNpcId(npc_isplayer(self) ? summon.forHero : summon.forNpc).value();
    wld_spawnnpcrange(self,int(instance),summon.count,summon.lifeTime);
    if(summon.selection==StockSpellSelection::Before)
      return true;
    }
  ++selection;
  return true;
  }
