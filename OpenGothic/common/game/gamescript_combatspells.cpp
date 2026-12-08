#include "gamescript.h"

#include "game/definitions/nativebasecatalog.h"
#include "gothic.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"

#include <algorithm>
#include <array>

int32_t GameScript::playerCrime(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("B_GETPLAYERCRIME.SLF") = self;
  constexpr size_t crimeType = 1, crimeDay = 2, crimeAbsolution = 46;
  const auto none = npcRuleInt("CRIME_NONE");
  const auto crime = self ? self->aivar[crimeType] : 0;
  const auto day   = self ? self->aivar[crimeDay] : 0;
  if(modkit::RpgCrimeRules::isCrimeExpired(activeRules(),crime,day,wld_getday(),npcRuleInt("CRIME_ATTACK")))
    return none;
  const auto recordedLevel = self ? self->aivar[crimeAbsolution] : 0;
  return recordedLevel<currentAbsolutionLevel(self) ? none : crime;
  }

void GameScript::memorizePlayerCrime(const std::shared_ptr<daedalus::INpc>& witness,
                                     const std::shared_ptr<daedalus::INpc>& offender, int32_t crime) {
  setNpcRuleInt("B_MEMORIZEPLAYERCRIME.CRIME",crime);
  storyActorSlot("B_MEMORIZEPLAYERCRIME.TAETER") = offender;
  storyActorSlot("B_MEMORIZEPLAYERCRIME.SLF") = witness;
  const auto& rules = activeRules();
  const bool useConfiguredExempt = rules.crime.hasWitnessExemptGuilds || !rules.crime.witnessExemptGuilds.empty();
  const bool exempt = useConfiguredExempt
                        ? modkit::RpgCrimeRules::isWitnessExempt(rules, witness ? int32_t(witness->guild) : -1)
                        : (witness!=nullptr && witness->guild==GIL_DMT);
  if(!npc_isplayer(offender) || witness==nullptr || exempt)
    return;

  if(crime>playerCrime(witness)) {
    adjustPetzCrime(witness,std::nullopt);
    adjustPetzCrime(witness,crime);
    }
  if(crime>=playerCrime(witness)) {
    constexpr size_t crimeType = 1, crimeDay = 2, crimeAbsolution = 46;
    witness->aivar[crimeType] = crime;
    witness->aivar[crimeDay] = wld_getday();
    witness->aivar[crimeAbsolution] = currentAbsolutionLevel(witness);
    }
  }

namespace {

constexpr std::array<std::string_view,4> petzCrimeKinds={
  "CRIME_MURDER","CRIME_THEFT","CRIME_ATTACK","CRIME_SHEEPKILLER",
  };

constexpr struct {
  std::string_view witnessSlot;
  std::string_view absolution;
  std::array<std::string_view,4> counters;
  } crimeJurisdictions[] = {
  {"C_NPCBELONGSTOOLDCAMP.SLF",   "ABSOLUTIONLEVEL_OLDCAMP",
   {"PETZCOUNTER_OLDCAMP_MURDER",   "PETZCOUNTER_OLDCAMP_THEFT",   "PETZCOUNTER_OLDCAMP_ATTACK",   "PETZCOUNTER_OLDCAMP_SHEEPKILLER"}},
  {"C_NPCBELONGSTOCITY.SLF",      "ABSOLUTIONLEVEL_CITY",
   {"PETZCOUNTER_CITY_MURDER",      "PETZCOUNTER_CITY_THEFT",      "PETZCOUNTER_CITY_ATTACK",      "PETZCOUNTER_CITY_SHEEPKILLER"}},
  {"C_NPCBELONGSTOMONASTERY.SLF", "ABSOLUTIONLEVEL_MONASTERY",
   {"PETZCOUNTER_MONASTERY_MURDER", "PETZCOUNTER_MONASTERY_THEFT", "PETZCOUNTER_MONASTERY_ATTACK", "PETZCOUNTER_MONASTERY_SHEEPKILLER"}},
  {"C_NPCBELONGSTOFARM.SLF",      "ABSOLUTIONLEVEL_FARM",
   {"PETZCOUNTER_FARM_MURDER",      "PETZCOUNTER_FARM_THEFT",      "PETZCOUNTER_FARM_ATTACK",      "PETZCOUNTER_FARM_SHEEPKILLER"}},
  {"C_NPCBELONGSTOBL.SLF",        "ABSOLUTIONLEVEL_BL",
   {"PETZCOUNTER_BL_MURDER",        "PETZCOUNTER_BL_THEFT",        "PETZCOUNTER_BL_ATTACK",        {}}},
  };

std::array<bool,std::size(crimeJurisdictions)> crimeJurisdictionMembership(const modkit::RulesDef& rules, const daedalus::INpc* witness) {
  std::array<bool,std::size(crimeJurisdictions)> out{};
  const auto guild = witness ? int32_t(witness->guild) : int32_t(GIL_NONE);
  const auto type  = witness ? int32_t(witness->type) : int32_t(NpcType::G2_AMBIENT);
  const int32_t idx = modkit::RpgCrimeRules::jurisdictionIndex(rules,guild,type);
  if(idx>=0 && size_t(idx)<out.size())
    out[size_t(idx)] = true;
  return out;
  }

}

void GameScript::loadNativeCrimeReports() {
  using Actor=std::shared_ptr<daedalus::INpc>;
  enum class Query { Greatest, Total, Absolution };
  static constexpr struct Report {
    const char* function;
    const char* witnessSlot;
    Query query;
    } reports[]={
    {"B_GETGREATESTPETZCRIME","B_GETGREATESTPETZCRIME.SLF",Query::Greatest},
    {"B_GETTOTALPETZCOUNTER","B_GETTOTALPETZCOUNTER.SLF",Query::Total},
    {"B_GETCURRENTABSOLUTIONLEVEL","B_GETCURRENTABSOLUTIONLEVEL.SLF",Query::Absolution},
    };
  for(const auto& report:reports) {
    auto callback = std::function<int32_t(Actor)>{[this,report](const Actor& witness) {
      storyActorSlot(report.witnessSlot) = witness;
      const auto membership=crimeJurisdictionMembership(activeRules(),witness.get());
      for(size_t i=0;i<std::size(crimeJurisdictions);++i) {
        const auto& jurisdiction=crimeJurisdictions[i];
        storyActorSlot(jurisdiction.witnessSlot) = witness;
        if(!membership[i])
          continue;
        if(report.query==Query::Absolution)
          return crimeAbsolutionLevels[i];
        uint32_t total=0;
        for(size_t j=0;j<jurisdiction.counters.size() && !jurisdiction.counters[j].empty();++j) {
          const auto count=petzCrimeCounters[i*jurisdiction.counters.size()+j];
          if(report.query==Query::Greatest && count>0)
            return npcRuleInt(petzCrimeKinds[j]);
          total+=uint32_t(count);
          }
        if(report.query==Query::Total)
          return std::bit_cast<int32_t>(total);
        }
      return report.query==Query::Greatest ? npcRuleInt("CRIME_NONE") : 0;
      }};
    nativeExternals.insert_or_assign(report.function,storygraph::makeNativeInternal(callback));
    }
  }

void GameScript::bindCrimeGlobals() {
  for(size_t i=0; i<std::size(crimeJurisdictions); ++i) {
    const auto& jurisdiction = crimeJurisdictions[i];
    bindRuntimeVariable(jurisdiction.absolution,crimeAbsolutionLevels[i]);
    for(size_t j=0; j<jurisdiction.counters.size(); ++j) {
      if(!jurisdiction.counters[j].empty())
        bindRuntimeVariable(jurisdiction.counters[j],petzCrimeCounters[i*jurisdiction.counters.size()+j]);
      }
    }
  }

int32_t GameScript::currentAbsolutionLevel(const std::shared_ptr<daedalus::INpc>& witness) {
  storyActorSlot("B_GETCURRENTABSOLUTIONLEVEL.SLF") = witness;
  const auto membership = crimeJurisdictionMembership(activeRules(),witness.get());
  for(size_t i=0; i<std::size(crimeJurisdictions); ++i) {
    const auto& jurisdiction = crimeJurisdictions[i];
    storyActorSlot(jurisdiction.witnessSlot) = witness;
    if(membership[i])
      return crimeAbsolutionLevels[i];
    }
  return 0;
  }

void GameScript::adjustPetzCrime(const std::shared_ptr<daedalus::INpc>& witness, std::optional<int32_t> newCrime) {
  if(newCrime) {
    setNpcRuleInt("B_ADDPETZCRIME.CRIME",*newCrime);
    storyActorSlot("B_ADDPETZCRIME.SLF") = witness;
    } else {
    storyActorSlot("B_DELETEPETZCRIME.SLF") = witness;
    }
  const auto membership = crimeJurisdictionMembership(activeRules(),witness.get());
  for(size_t i=0; i<std::size(crimeJurisdictions); ++i) {
    const auto& jurisdiction = crimeJurisdictions[i];
    storyActorSlot(jurisdiction.witnessSlot) = witness;
    if(!membership[i])
      continue;
    const auto crime = newCrime ? *newCrime : playerCrime(witness);
    for(size_t j=0; j<petzCrimeKinds.size(); ++j) {
      if(jurisdiction.counters[j].empty() || crime!=npcRuleInt(petzCrimeKinds[j]))
        continue;
      auto& counter = petzCrimeCounters[i*jurisdiction.counters.size()+j];
      counter += newCrime ? 1 : -1;
      }
    }
  }

bool GameScript::belongsToCity(const std::shared_ptr<daedalus::INpc>& npc) {
  constexpr size_t city = 1; // crimeJurisdictions index
  storyActorSlot("C_NPCBELONGSTOCITY.SLF") = npc;
  storyActorSlot("C_NPCBELONGSTOOLDCAMP.SLF") = npc;
  return crimeJurisdictionMembership(activeRules(),npc.get())[city];
  }

bool GameScript::isToughGuy(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("C_NPCISTOUGHGUY.SLF") = self;
  constexpr size_t tough = 57;
  const auto guild = self ? uint32_t(self->guild) : GIL_NONE;
  const int32_t aivarTough = self ? self->aivar[tough] : 0;
  if(!rpgGuildTable.isStandaloneDefaults())
    return modkit::RpgCrimeRules::isToughGuy(rpgGuildTable,guild,aivarTough);
  return aivarTough==1 || guild==GIL_PIR || guild==GIL_BDT || guild==GIL_DJG || guild==GIL_SLD;
  }

bool GameScript::wantsToCallGuards(const std::shared_ptr<daedalus::INpc>& npc) {
  storyActorSlot("C_WANTTOCALLGUARDS.SLF") = npc;
  const auto self = nativeNpc("SELF");
  constexpr size_t partyMember = 15; // AIV_PARTYMEMBER
  if(self==nullptr || self->aivar[partyMember]!=0 || npc==nullptr)
    return false;
  if(!rpgGuildTable.isStandaloneDefaults())
    return modkit::RpgCrimeRules::wantsToCallGuards(rpgGuildTable,uint32_t(npc->guild),self->aivar[partyMember]);
  const auto guild = npc->guild;
  return guild==GIL_BAU || guild==GIL_SLD || guild==GIL_VLK || guild==GIL_MIL || guild==GIL_PAL;
  }

void GameScript::callGuards() {
  const auto self = nativeNpc("SELF");
  if(!wantsToCallGuards(self))
    return;
  constexpr size_t attackReason = 9; // AIV_ATTACKREASON
  const auto reason = [&](std::string_view name) { return self->aivar[attackReason]==npcRuleInt(name); };
  const auto shout = [&](std::string_view line, bool sendFightSound) {
    const auto other = nativeNpc("OTHER");
    sayToNpc(self,other,line,true);
    if(sendFightSound)
      npc_sendpassiveperc(self,PERC_ASSESSFIGHTSOUND,self,other);
    };
  const auto callForHelp = [&] {
    const auto guild = self->guild;
    if(guild==GIL_SLD || guild==GIL_PAL || guild==GIL_MIL)
      shout("$ALARM",true);
    else if(!isToughGuy(self))
      shout("$GUARDS",true);
    };

  if(reason("AR_GUARDCALLEDTOROOM") || reason("AR_GUARDCALLEDTOTHIEF") ||
     reason("AR_GUARDSTOPSFIGHT") || reason("AR_GUARDCALLEDTOKILL")) {
    shout("$ALARM",false);
    return;
    }
  if(reason("AR_HUMANMURDEREDHUMAN") || reason("AR_GUILDENEMY")) {
    callForHelp();
    return;
    }
  if(reason("AR_GUARDSTOPSINTRUDER")) {
    shout("$ALARM",true);
    return;
    }
  if(reason("AR_USEMOB") || reason("AR_THEFT") || reason("AR_REACTTOWEAPON")) {
    if(!isToughGuy(self))
      shout("$GUARDS",true);
    return;
    }
  if(reason("AR_CLEARROOM"))
    callForHelp();
  }

void GameScript::startNpcAttack(const std::shared_ptr<daedalus::INpc>& attacker,
                                const std::shared_ptr<daedalus::INpc>& target, int32_t reason, int32_t wait) {
  setNpcRuleInt("B_ATTACK.WAIT",wait);
  setNpcRuleInt("B_ATTACK.ATTACK_REASON",reason);
  storyActorSlot("B_ATTACK.OTH") = target;
  storyActorSlot("B_ATTACK.SLF") = attacker;
  const auto self = [&] { return nativeNpc("B_ATTACK.SLF"); };
  const auto other = [&] { return nativeNpc("B_ATTACK.OTH"); };
  const auto value = [this](std::string_view name) { return npcRuleInt(name); };
  const auto current = [&](uint16_t index) {
    const auto actor = self();
    return actor ? actor->aivar[index] : 0;
    };
  const auto assign = [&](uint16_t index,int32_t val) {
    if(const auto actor = self())
      actor->aivar[index] = val;
    };

  constexpr uint16_t invincible = 4, lastTarget = 7, attackReason = 9, waitBeforeAttack = 23;
  constexpr uint16_t lastPlayerReason = 47, enemyOverride = 61, lastFightComment = 64;
  const auto no = value("FALSE");
  assign(waitBeforeAttack,npcRuleInt("B_ATTACK.WAIT"));
  if(npcRuleInt("B_ATTACK.ATTACK_REASON")==value("AR_SUDDENENEMYINFERNO")) {
    assign(enemyOverride,no);
    npc_sendpassiveperc(self(),PERC_ASSESSFIGHTSOUND,self(),other());
    }

  if(npc_isinstate(self(),int(ZS_Talk))) {
    assign(invincible,no);
    if(const auto actor = other())
      actor->aivar[invincible] = no;
    }

  const auto targetMemory = self();
  const auto targetId = hlp_getinstanceid(other());
  const bool sameTarget = (targetMemory ? targetMemory->aivar[lastTarget] : 0)==targetId;
  const bool attacking = npc_isinstate(self(),int(ZS_Attack));
  bool changeReason = true;
  if(sameTarget && attacking) {
    const bool strongerReason = npcRuleInt("B_ATTACK.ATTACK_REASON")>current(attackReason);
    const bool wantsToKill = hasAttackReasonToKill(self());
    changeReason = strongerReason && !wantsToKill;
    }
  if(changeReason) {
    assign(attackReason,npcRuleInt("B_ATTACK.ATTACK_REASON"));
    if(npc_isplayer(other()))
      assign(lastPlayerReason,npcRuleInt("B_ATTACK.ATTACK_REASON"));
    }

  const auto hasReason = [&](std::string_view name) { return current(attackReason)==value(name); };
  const auto memorize = [&](std::string_view name) {
    memorizePlayerCrime(self(),other(),value(name));
    };
  if(hasReason("AR_SHEEPKILLER"))
    memorize("CRIME_SHEEPKILLER");
  if(hasReason("AR_REACTTOWEAPON") || hasReason("AR_REACTTODAMAGE")) {
    const auto actor = self();
    const bool friendNpc = actor && actor->type==NpcType::G2_FRIEND;
    const bool targetPlayer = npc_isplayer(other());
    const bool toughGuy = isToughGuy(self());
    if(!(friendNpc && targetPlayer) && !toughGuy)
      memorize("CRIME_ATTACK");
    }
  if(hasReason("AR_USEMOB") || hasReason("AR_THEFT"))
    memorize("CRIME_THEFT");
  if(hasReason("AR_HUMANMURDEREDHUMAN"))
    memorize("CRIME_MURDER");

  if(npc_isinstate(self(),int(ZS_Attack)))
    return;
  if(hasReason("AR_KILL"))
    setCombatAttitude(self(),ATT_HOSTILE);
  if(npc_isplayer(other())) {
    assign(0,value("FIGHT_CANCEL"));
    assign(lastFightComment,no);
    }
  if(!npc_isinstate(self(),int(ZS_Talk)))
    npc_clearaiqueue(self());
  clearPerceptions(self());
  npc_settarget(self(),other());
  const auto mustStand = npcBodyStateContains(self(),BS_LIE);
  ai_startstate(self(),int(ZS_Attack),mustStand ? 1 : 0,"");
  }

void GameScript::loadNativeEquipment() {
  if(!nativeRoutineProgram)
    return;
  using NpcRef = std::shared_ptr<daedalus::INpc>;
  const auto bind = [this]<class R,class... P>(std::string_view name,const std::function<R(P...)>& callback) {
    nativeExternals.insert_or_assign(std::string(name),storygraph::makeNativeInternal(callback));
    };
  bind("B_CREATEAMMO",std::function<void(NpcRef)>{[this](NpcRef self) {
    createAmmo(self);
    }});
  bind("B_SELECTWEAPON",std::function<void(NpcRef,NpcRef)>{[this](NpcRef self,NpcRef other) {
    selectWeapon(self,other);
    }});
  bind("B_SELECTSPELL",std::function<bool(NpcRef,NpcRef)>{[this](NpcRef self,NpcRef other) {
    return chooseCombatSpell(self,other);
    }});
  bind("B_READYSPELL",std::function<void(NpcRef,int32_t,int32_t)>{[this](NpcRef self,int32_t spell,int32_t mana) {
    readySpell(self,spell,mana);
    }});
  bind("C_NPCHASATTACKREASONTOKILL",std::function<bool(NpcRef)>{[this](NpcRef self) {
    return hasAttackReasonToKill(self);
    }});
  bind("C_NPCISUNDEAD",std::function<bool(NpcRef)>{[this](NpcRef npc) {
    return isUndeadNpc(npc);
    }});
  bind("C_NPCISEVIL",std::function<bool(NpcRef)>{[this](NpcRef npc) {
    return isEvilNpc(npc);
    }});
  }

void GameScript::createAmmo(const std::shared_ptr<daedalus::INpc>& self) {
  storyActorSlot("B_CREATEAMMO.SLF") = self;
  std::shared_ptr<daedalus::IItem> weapon;
  if(npc_isinfightmode(self,int32_t(FightMode::FMODE_FAR)))
    weapon = npc_getreadiedweapon(self);
  else if(npc_hasequippedrangedweapon(self))
    weapon = npc_getequippedrangedweapon(self);
  else
    return;
  storyActorSlot("B_CREATEAMMO.RANGEDWEAPON") = weapon;
  if(!weapon)
    return;

  const auto ammo = weapon->munition;
  if((ammo==int32_t(findSymbolIndex("ITRW_ARROW")) || ammo==int32_t(findSymbolIndex("ITRW_BOLT"))) && npc_hasitems(self,ammo)<10)
    createinvitems(self,ammo,10);
  }

void GameScript::selectWeapon(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("B_SELECTWEAPON.OTH") = other;
  storyActorSlot("B_SELECTWEAPON.SLF") = self;
  const auto body = npc_getbodystate(self);
  // All three stock checks run before branching, leaving the last helper arguments in its symbols.
  storyActorSlot("C_BODYSTATECONTAINS.SLF") = self;
  setNpcRuleInt("C_BODYSTATECONTAINS.BODYSTATE",BS_FALL);
  if(ActivityDefinitions::bodyStateContains(body,BS_DIVE) || ActivityDefinitions::bodyStateContains(body,BS_SWIM) ||
     ActivityDefinitions::bodyStateContains(body,BS_FALL))
    return;
  if(chooseCombatSpell(self,other))
    return;

  const auto mode = [&](FightMode value) { return npc_isinfightmode(self,int32_t(value)); };
  const auto ready = [&](bool ranged) {
    if(!mode(FightMode::FMODE_NONE))
      ai_removeweapon(self);
    if(ranged)
      ai_readyrangedweapon(self);
    else
      ai_readymeleeweapon(self);
    };
  if(mode(FightMode::FMODE_MAGIC)) {
    ready(false);
    return;
    }
  const auto distance = npc_getdisttonpc(self,other);
  const auto inner = npcRuleInt("FIGHT_DIST_RANGED_INNER");
  const auto outer = npcRuleInt("FIGHT_DIST_RANGED_OUTER");
  const bool melee = npc_hasequippedmeleeweapon(self);
  const bool ranged = npc_hasequippedrangedweapon(self);
  if(mode(FightMode::FMODE_FAR) && (!melee || distance>inner))
    return;
  if(mode(FightMode::FMODE_MELEE) && (!ranged || distance<=outer))
    return;
  if(distance<=outer && melee) {
    ready(false);
    return;
    }
  if(hasAttackReasonToKill(self) && distance>inner && ranged) {
    ready(true);
    return;
    }
  if(mode(FightMode::FMODE_NONE))
    ready(!melee && ranged);
  }

bool GameScript::chooseCombatSpell(const std::shared_ptr<daedalus::INpc>& self, const std::shared_ptr<daedalus::INpc>& other) {
  storyActorSlot("B_SELECTSPELL.OTH") = other;
  storyActorSlot("B_SELECTSPELL.SLF") = self;
  constexpr size_t selection = 20; // AIV_SELECTSPELL
  constexpr size_t species = 43;   // AIV_MM_REAL_ID
  constexpr size_t magicUser = 51;  // AIV_MAGICUSER
  const auto number = [&](std::string_view name) { return npcRuleInt(name); };
  const auto grant = [&](std::initializer_list<std::string_view> items) {
    for(const auto name:items) {
      const auto item = int32_t(findSymbolIndex(name));
      if(npc_hasitems(self,item)==0)
        createinvitems(self,item,1);
      }
    };
  const auto ready = [&](std::string_view spell, std::string_view cost) {
    readySpell(self,number(spell),number(cost));
    return true;
    };
  const auto distance = [&] { return npc_getdisttonpc(self,other); };
  const auto frozen = [&] { return npc_isinstate(other,int32_t(findSymbolIndex("ZS_MAGICFREEZE"))); };

  const auto guild = self ? self->guild : 0;
  const auto otherGuild = other ? other->guild : 0;
  const auto magic = self && self->aivar[magicUser]==number("MAGIC_ALWAYS");
  const auto player = npc_isplayer(other);
  if(otherGuild<int32_t(GIL_SEPERATOR_HUM) && player && self && self->type==NpcType::G2_FRIEND) {
    if(!magic && guild!=GIL_KDF)
      return false;
    grant({"ITRU_SLEEP"});
    return ready("SPL_SLEEP","SPL_COST_SLEEP");
    }

  if(magic && guild==GIL_DMT) {
    grant({"ITRU_INSTANTFIREBALL","ITRU_DEATHBOLT","ITRU_DEATHBALL","ITRU_FIRERAIN",
           "ITRU_THUNDERSTORM","ITRU_LIGHTNINGFLASH","ITRU_FIRESTORM","ITRU_SKULL"});
    if(hlp_getinstanceid(storyActorSlot("DMT_1299_OBERDEMENTOR_DI"))==hlp_getinstanceid(self))
      return ready("SPL_SKULL","SPL_COST_SKULL");
    if(npc_isdrawingweapon(self)!=0)
      return true;
    auto& ordinal = self->aivar[selection];
    if(ordinal<=0) {
      const auto roll = hlp_random(10);
      setNpcRuleInt("B_SELECTSPELL.DK_RND",roll);
      ordinal+=roll;
      }
    if(ordinal<10) {
      const auto chapter = number("KAPITEL");
      if(chapter<=3)
        return ready("SPL_INSTANTFIREBALL","SPL_COST_INSTANTFIREBALL");
      if(chapter<=4)
        return ready("SPL_DEATHBOLT","SPL_COST_DEATHBOLT");
      return ready("SPL_DEATHBALL","SPL_COST_DEATHBALL");
      }
    if(ordinal==10) {
      ordinal=11;
      const auto roll = hlp_random(100);
      setNpcRuleInt("B_SELECTSPELL.DK_MEGA",roll);
      if(roll<=2)
        return ready("SPL_FIRERAIN","SPL_COST_FIRERAIN");
      if(roll<=5)
        return ready("SPL_THUNDERSTORM","SPL_COST_THUNDERSTORM");
      if(roll<=10)
        return ready("SPL_LIGHTNINGFLASH","SPL_COST_LIGHTNINGFLASH");
      return ready("SPL_FIRESTORM","SPL_COST_FIRESTORM");
      }
    if(ordinal==12)
      ordinal=0;
    return true;
    }

  if(magic || guild==GIL_KDF) {
    grant({"ITRU_CONCUSSIONBOLT","ITRU_INSTANTFIREBALL","ITRU_DEATHBALL","ITRU_FULLHEAL"});
    // Some stock checks intentionally read the invocation's SELF and OTHER.
    const auto current = nativeNpc("SELF");
    if((current ? current->attribute[ATR_HITPOINTS] : 0)<100)
      return ready("SPL_FULLHEAL","SPL_COST_FULLHEAL");
    if(!hasAttackReasonToKill(current))
      return ready("SPL_CONCUSSIONBOLT","SPL_COST_CONCUSSIONBOLT");
    const auto raven = hlp_getinstanceid(storyActorSlot("RAVEN"));
    const auto currentTarget = hlp_getinstanceid(storyActorSlot("OTHER"));
    const auto immortal = current && int32_t(current->flags)==number("NPC_FLAG_IMMORTAL");
    if(raven==currentTarget || immortal)
      return ready("SPL_DEATHBALL","SPL_COST_DEATHBALL");
    return ready("SPL_INSTANTFIREBALL","SPL_COST_INSTANTFIREBALL");
    }

  if(guild==GIL_PAL) {
    if(int32_t(self->fight_tactic)==number("FAI_NAILED"))
      return false;
    grant({"ITRU_PALHOLYBOLT"});
    const auto evil = isEvilNpc(other);
    const auto far = distance()>number("FIGHT_DIST_MELEE");
    return evil && far && ready("SPL_PALHOLYBOLT","SPL_COST_PALHOLYBOLT");
    }

  if(guild==GIL_SKELETON_MAGE) {
    grant({"ITRU_SUMSKEL","ITRU_ICECUBE","ITRU_ICEBOLT"});
    auto& ordinal = self->aivar[selection];
    if(ordinal>=6)
      ordinal=1;
    const auto targetFrozen = frozen();
    if(ordinal==0 && !targetFrozen)
      return ready("SPL_ICECUBE","SPL_COST_ICECUBE");
    if(ordinal==1)
      return ready("SPL_SUMMONSKELETON","SPL_COST_SUMMONSKELETON");
    return ready("SPL_ICEBOLT","SPL_COST_ICEBOLT");
    }

  if(guild==GIL_ICEGOLEM) {
    grant({"ITRU_ICECUBE"});
    const auto targetFrozen = frozen();
    const auto close = distance()<number("FIGHT_DIST_MELEE");
    return !targetFrozen && !close && ready("SPL_ICECUBE","SPL_COST_ICECUBE");
    }
  if(guild==GIL_FIREGOLEM) {
    grant({"ITRU_INSTANTFIREBALL"});
    return distance()>number("FIGHT_DIST_MELEE") && ready("SPL_INSTANTFIREBALL","SPL_COST_INSTANTFIREBALL");
    }

  const auto kind = self ? self->aivar[species] : 0;
  if(kind==number("ID_DRAGON_SWAMP") || kind==number("ID_DRAGON_ROCK") ||
     kind==number("ID_DRAGON_FIRE") || kind==number("ID_DRAGON_ICE")) {
    grant({"ITRU_INSTANTFIREBALL"});
    return distance()>number("FIGHT_DIST_DRAGON_MAGIC") && ready("SPL_INSTANTFIREBALL","SPL_COST_INSTANTFIREBALL");
    }
  if(kind==number("ID_DRAGON_UNDEAD")) {
    npc_clearaiqueue(nativeNpc("SELF"));
    grant({"ITRU_DEATHBALL"});
    return distance()>number("FIGHT_DIST_DRAGON_MAGIC") && ready("SPL_DEATHBALL","SPL_COST_DEATHBALL");
    }
  if(kind==number("ID_ORCSHAMAN")) {
    grant({"ITRU_INSTANTFIREBALL"});
    return distance()>number("FIGHT_DIST_MELEE") && ready("SPL_INSTANTFIREBALL","SPL_COST_INSTANTFIREBALL");
    }
  return false;
  }

void GameScript::readySpell(const std::shared_ptr<daedalus::INpc>& self, int32_t spell, int32_t mana) {
  setNpcRuleInt("B_READYSPELL.MANA",mana);
  setNpcRuleInt("B_READYSPELL.SPELL",spell);
  storyActorSlot("B_READYSPELL.SLF") = self;
  if(self) {
    // The stock function adds the full cost whenever the corresponding attribute is too low.
    if(self->attribute[NpcAttribute::mana_max]<mana)
      npc_changeattribute(self,ATR_MANAMAX,mana);
    if(self->attribute[NpcAttribute::mana]<mana)
      npc_changeattribute(self,ATR_MANA,mana);
    }
  if(npc_isdrawingspell(self)==spell || npc_getactivespell(self)==spell)
    return;
  if(npc_getactivespell(self)!=-1)
    ai_removeweapon(self);
  ai_readyspell(self,spell,mana);
  }

bool GameScript::isCanyonRazor(const std::shared_ptr<daedalus::INpc>& actor) {
  storyActorSlot("C_IAMCANYONRAZOR.SLF") = actor;
  const auto id=hlp_getinstanceid(actor);
  bool found=false;
  for(const auto suffix:{"01","02","03","04","05","06","07","08","09","10"}) {
    const auto razor=hlp_getnpc(int32_t(findSymbolIndex(std::string("CANYONRAZOR")+suffix)));
    storyActorSlot(std::string("C_IAMCANYONRAZOR.RAZ")+suffix) = razor;
    found |= hlp_getinstanceid(razor)==id;
    }
  return found;
  }

bool GameScript::dropsUnconsciousNpc() {
  constexpr size_t dropDeadAndKill=52; // AIV_DROPDEADANDKILL
  constexpr auto humanSeparator=int32_t(GIL_SEPERATOR_HUM);
  const auto excluded=[](const auto& actor) {
    const auto guild=actor ? int32_t(actor->guild) : int32_t(GIL_NONE);
    return guild==GIL_BDT || guild==GIL_DMT;
    };
  const auto other=nativeNpc("OTHER");
  if(other && (other->aivar[dropDeadAndKill]==1 || int32_t(other->guild)>humanSeparator || excluded(other)))
    return false;
  const auto self=nativeNpc("SELF");
  return !self || (int32_t(self->guild)<humanSeparator && self->aivar[dropDeadAndKill]==0 && !excluded(self));
  }

void GameScript::showRemainingCanyonRazors() {
  const auto left = std::to_string(std::bit_cast<int32_t>(10u-uint32_t(deathProgress.canyonRazors)));
  setNpcRuleString("B_COUNTCANYONRAZOR.CANYONRAZORLEFT",left);
  const auto text = left+std::string(npcRuleString("PRINT_ADDON_CANYONRAZORSLEFT"));
  setNpcRuleString("B_COUNTCANYONRAZOR.CANYONRAZORTEXT",text);
  ai_printscreen(text,-1,npcRuleInt("YPOS_GOLDGIVEN"),npcRuleString("FONT_SCREENSMALL"),2);
  }

void GameScript::settleNpcInventory(Npc& npc,bool death) {
  const int32_t prevInvChapter = npc.handle().aivar[49];
  const auto run = [&](std::string_view name) {
    const auto result = callStoryFunction(name,&npc,findNpc(nativeNpc("OTHER")),{&npc});
    if(!result.ok)
      throw std::runtime_error(std::string(name)+": "+result.error);
    };
  run("B_GIVETRADEINV");
  if(hasModAddedTrades && !death && !isDead(npc) && !isUnconscious(npc) &&
     npc.handle().aivar[49] > prevInvChapter) {
    applyModAddedTrades(std::static_pointer_cast<daedalus::INpc>(npc.handlePtr()));
    }
  if(death)
    giveDeathTrophies(std::static_pointer_cast<daedalus::INpc>(npc.handlePtr()));
  run("B_CLEARRUNEINV");
  }

bool GameScript::runDeadState(Npc& npc, std::string_view functionName, int& result) {
  // These AIVAR slots belong to the verified NotR program.
  constexpr size_t sawCrime = 1;
  constexpr size_t ransacked = 10;
  constexpr size_t partyMember = 15;
  constexpr size_t victoryXpGiven = 16;
  constexpr size_t deathHandled = 19; // AIV_TAPOSITION
  constexpr size_t monsterId = 43;
  constexpr size_t killedByPlayer = 67;
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());

  if(functionName=="ZS_DEAD_LOOP") {
    if(self->aivar[deathHandled]==0) {
      countDragonDeaths(self);
      self->aivar[deathHandled] = 1;
      }
    result = LOOP_CONTINUE;
    return true;
    }
  if(functionName!="ZS_DEAD")
    return false;

  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto namedNpc = [&](std::string_view name) {
    return std::dynamic_pointer_cast<daedalus::INpc>(storyActorSlot(name));
    };
  const auto matches = [&](std::string_view name) {
    return hlp_getinstanceid(self)==hlp_getinstanceid(namedNpc(name));
    };
  const auto number = [&](std::string_view name) { return npcRuleInt(name); };
  const auto setNumber = [&](std::string_view name, int32_t value) { setNpcRuleInt(name,value); };
  const auto increment=[](int32_t& count) { count=std::bit_cast<int32_t>(uint32_t(count)+1u); };

  self->aivar[ransacked] = 0;
  self->aivar[partyMember] = 0;
  stopLookAtNpc(self);
  ai_stoppointat(self);

  const auto winner = other();
  if(self->aivar[victoryXpGiven]==0 && (npc_isplayer(winner) || (winner && winner->aivar[partyMember]==1))) {
    const int32_t xpPerVictory = (owner.contentRegistry().isFrozen() && owner.contentRegistry().hasCustomRules())
                                   ? activeRules().progression.xpPerVictory
                                   : number("XP_PER_VICTORY");
    givePlayerXp(self->level*xpPerVictory);
    self->aivar[victoryXpGiven] = 1;
    }

  if(isCanyonRazor(self)) {
    increment(deathProgress.canyonRazors);
    if(number("MIS_ADDON_GREG_CLEARCANYON")==number("LOG_RUNNING"))
      showRemainingCanyonRazors();
    }

  if(self->aivar[monsterId]==number("ID_SWAMPDRONE")) {
    const auto target = other();
    if(npc_getdisttonpc(self,target)<300)
      target->attribute[NpcAttribute::hitpoints] -= 50;
    }
  if(matches("DIEGOOW"))
    setNumber("DIEGO_ISDEAD",1);

  if(npc_isplayer(other())) {
    self->aivar[killedByPlayer] = 1;
    if(dropsUnconsciousNpc())
      increment(deathProgress.madKills);
    const auto running = number("LOG_RUNNING");
    if(number("MIS_FESTER_KILLBUGS")==running && self->guild==number("GIL_GIANT_BUG"))
      increment(deathProgress.festerBugs);
    if(number("MIS_KROKOJAGD")==running && matches("SWAMPRAT"))
      increment(deathProgress.jackCrocodiles);
    if(matches("RAMON"))
      setNumber("PLAYER_HASTALKEDTOBANDITCAMP",1);
    if(matches("FRANCO")) {
      if(number("MIS_HLPLOGAN")==running)
        setNumber("MIS_HLPLOGAN",number("LOG_OBSOLETE"));
      if(number("MIS_HLPEDGOR")==running)
        setNumber("MIS_HLPEDGOR",number("LOG_OBSOLETE"));
      }
    if(matches("FORTUNO"))
      log_settopicstatus(npcRuleString("TOPIC_ADDON_FORTUNO"),number("LOG_OBSOLETE"));
    }

  if(matches("GOLDMINECRAWLER")) {
    if(deathProgress.bloodwynSpawned==0 && deathProgress.minecrawlers>=9) {
      ai_teleport(namedNpc("BLOODWYN"),"ADW_MINE_TO_MC_03");
      startOtherRoutine(namedNpc("BLOODWYN"),"MINE");
      givePlayerXp(number("XP_ADDON_BLOODYWYN"));
      deathProgress.bloodwynSpawned=1;
      } else {
      increment(deathProgress.minecrawlers);
      }
    }

  settleNpcInventory(npc,true);
  adjustPetzCrime(self,std::nullopt);
  self->aivar[sawCrime] = number("CRIME_NONE");
  ai_unequipweapons(self);
  self->aivar[deathHandled] = 0;
  result = 0;
  return true;
  }

bool GameScript::runUnconsciousState(Npc& npc, std::string_view functionName, int& result) {
  // These AIVAR slots belong to the verified NotR program.
  constexpr size_t fightResult = 0;
  constexpr size_t ransacked = 10;
  constexpr size_t guardPassage = 12;
  constexpr size_t partyMember = 15;
  constexpr size_t victoryXpGiven = 16;
  constexpr size_t arenaFight = 45;
  constexpr size_t attackReason = 47;
  constexpr size_t duelCounted = 48;
  constexpr size_t magic = 51;
  constexpr size_t defeatedByPlayer = 66;
  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return nativeNpc("OTHER"); };
  const auto hero = [&] { return nativeNpc("HERO"); };
  const auto number = [&](std::string_view name) { return npcRuleInt(name); };
  const auto namedId = [&](std::string_view name) { return hlp_getinstanceid(storyActorSlot(name)); };
  const auto startState = [&](std::string_view name) { ai_startstate(self,int(findFunction(name).ptr),0,""); };

  result = 0;
  if(functionName=="ZS_UNCONSCIOUS_LOOP") {
    result = npc_getstatetime(self)<number("HAI_TIME_UNCONSCIOUS") ? LOOP_CONTINUE : LOOP_END;
    return true;
    }

  if(functionName=="ZS_UNCONSCIOUS") {
    npc_percenable(self,PERC_ASSESSMAGIC,int(findFunction("B_ASSESSMAGIC").ptr));
    const auto body = npc_getbodystate(self);
    const bool diving = ActivityDefinitions::bodyStateContains(body,BS_DIVE);
    const bool swimming = ActivityDefinitions::bodyStateContains(body,BS_SWIM);
    // The second stock check leaves its arguments in the saved VM symbols.
    setNpcRuleInt("C_BODYSTATECONTAINS.BODYSTATE",BS_SWIM);
    storyActorSlot("C_BODYSTATECONTAINS.SLF") = self;
    if(diving || swimming) {
      npc_clearaiqueue(self);
      clearPerceptions(self);
      startState("ZS_DEAD");
      return true;
      }

    self->aivar[guardPassage] = number("GP_NONE");
    npc_setrefusetalk(self,0);
    npc_settempattitude(self,npc_getpermattitude(self,hero()));
    stopLookAtNpc(self);
    ai_stoppointat(self);
    if(npc_isplayer(other()) && self->guild<int32_t(GIL_SEPERATOR_HUM)) {
      self->aivar[defeatedByPlayer] = 1;
      self->aivar[fightResult] = number("FIGHT_LOST");
      if(self->guild==GIL_SLD && self->aivar[duelCounted]==0 && self->aivar[attackReason]==number("AR_NONE")) {
        setNpcRuleInt("SLD_DUELLE_GEWONNEN",npcRuleInt("SLD_DUELLE_GEWONNEN")+1);
        self->aivar[duelCounted] = 1;
        }
      if(self->aivar[arenaFight]==number("AF_RUNNING"))
        self->aivar[arenaFight] = number("AF_AFTER");
      }
    if(const auto winner = other(); npc_isplayer(self) && winner) {
      winner->aivar[fightResult] = number("FIGHT_WON");
      if(winner->aivar[arenaFight]==number("AF_RUNNING"))
        winner->aivar[arenaFight] = number("AF_AFTER");
      }

    settleNpcInventory(npc,false);
    const auto winner = other();
    if(self->aivar[victoryXpGiven]==0 && ((winner && winner->aivar[partyMember]==1) || npc_isplayer(winner))) {
      const int32_t xpPerVictory = (owner.contentRegistry().isFrozen() && owner.contentRegistry().hasCustomRules())
                                     ? activeRules().progression.xpPerVictory
                                     : number("XP_PER_VICTORY");
      givePlayerXp(self->level*xpPerVictory);
      self->aivar[victoryXpGiven] = 1;
      }
    ai_unequipweapons(self);
    if(namedId("CIPHER")==hlp_getinstanceid(other()) && namedId("DAR")==hlp_getinstanceid(self))
      setNpcRuleInt("DAR_LOSTAGAINSTCIPHER",1);
    return true;
    }

  if(functionName!="ZS_UNCONSCIOUS_END")
    return false;
  self->aivar[ransacked] = 0;
  ai_standup(self);
  if(npc_isplayer(self))
    return true;
  if(namedId("RAVEN")==hlp_getinstanceid(self)) {
    self->aivar[magic] = number("MAGIC_ALWAYS");
    startNpcAttack(self,hero(),number("AR_GUILDENEMY"),0);
    return true;
    }

  const auto distance = npc_getdisttonpc(self,other());
  const auto canSee = npc_canseenpcfreelos(self,other());
  if(distance<crimePercDistInt("PERC_DIST_INTERMEDIAT") && canSee) {
    turnToNpc(self,other());
    const auto attitude = npc_getpermattitude(self,other());
    const auto toughGuy = isToughGuy(self);
    const bool threatens = int32_t(self->type)!=number("NPCTYPE_FRIEND") && attitude!=ATT_HOSTILE && toughGuy!=0;
    sayToNpc(self,other(),threatens ? "$NEXTTIMEYOUREINFORIT" : "$OHMYHEAD");
    }
  npc_perceiveall(self);
  // Both detections run. A melee item overrides ITEM when both searches succeed.
  const bool ranged = wld_detectitem(self,ITM_CAT_FF);
  const bool melee = wld_detectitem(self,ITM_CAT_NF);
  if(ranged || melee) {
    const auto item = std::dynamic_pointer_cast<daedalus::IItem>(storyActorSlot("ITEM"));
    if(hlp_isvaliditem(item) && npc_getdisttoitem(self,item)<=500)
      ai_takeitem(self,item);
    }
  ai_equipbestmeleeweapon(self);
  ai_equipbestrangedweapon(self);
  startState("ZS_HEALSELF");
  return true;
  }

bool GameScript::runHealSelf(Npc& npc, std::string_view functionName, int& result) {
  result = 0;
  if(functionName=="ZS_HEALSELF") {
    // The stock minimal perception setup only enables these entries.
    npc.handle().senses = int32_t(SensesBit::SENSE_SEE|SensesBit::SENSE_HEAR);
    npc.handle().senses_range = crimePercDistInt("PERC_DIST_ACTIVE_MAX");
    npc.setPerceptionEnable(PERC_ASSESSMAGIC,findFunction("B_ASSESSMAGIC").ptr);
    npc.setPerceptionEnable(PERC_ASSESSDAMAGE,findFunction("B_ASSESSDAMAGE").ptr);
    npc.setPerceptionEnable(PERC_ASSESSMURDER,findFunction("B_ASSESSMURDER").ptr);
    npc.setPerceptionEnable(PERC_ASSESSTHEFT,findFunction("B_ASSESSTHEFT").ptr);
    npc.setPerceptionEnable(PERC_ASSESSUSEMOB,findFunction("B_ASSESSUSEMOB").ptr);
    npc.setPerceptionEnable(PERC_ASSESSENTERROOM,findFunction("B_ASSESSPORTALCOLLISION").ptr);
    return true;
    }
  if(functionName=="ZS_HEALSELF_END")
    return true;
  if(functionName!="ZS_HEALSELF_LOOP")
    return false;

  if(npc.attribute(ATR_HITPOINTS)!=npc.attribute(ATR_HITPOINTSMAX)) {
    static constexpr std::string_view potions[] = {"ITPO_HEALTH_03", "ITPO_HEALTH_02", "ITPO_HEALTH_01"};
    for(const auto potion : potions) {
      const auto item = findItemInstance(potion).value();
      if(int(npc.itemCount(item))>0) {
        npc.aiPush(AiQueue::aiUseItem(int32_t(item)));
        result = LOOP_CONTINUE;
        return true;
        }
      }
    }
  npc.clearAiQueue();
  result = LOOP_END;
  return true;
  }

bool GameScript::runSpellVictimState(Npc& npc, std::string_view name, int& result) {
  enum class Kind { Inflate, Drain, Swarm };
  struct TimedSpell {
    Kind kind;
    std::string_view state, restart, spellId, duration, damage, victimLoop, victimTransition;
    size_t lastSecond;
    };
  static constexpr TimedSpell spells[] = {
    {Kind::Inflate,"ZS_INFLATE","B_RESTARTINFLATE","SPL_INFLATE","SPL_TIME_INFLATE","SPL_INFLATE_DAMAGE",
     "S_INFLATE_VICTIM","T_STAND_2_INFLATE_VICTIM",77},
    {Kind::Drain,"ZS_SUCKENERGY","B_RESTARTSUCKENERGY","SPL_SUCKENERGY","SPL_TIME_SUCKENERGY","SPL_SUCKENERGY_DAMAGE",
     "S_SUCKENERGY_VICTIM","T_STAND_2_SUCKENERGY_VICTIM",79},
    {Kind::Swarm,"ZS_SWARM","B_RESTARTSWARM","SPL_SWARM","SPL_TIME_SWARM","SPL_SWARM_DAMAGE",
     "S_SWARM_VICTIM","T_STAND_2_SWARM_VICTIM",78},
    };
  const auto* spell = std::find_if(std::begin(spells),std::end(spells),[&](const auto& s) {
    return name.starts_with(s.state) || name==s.restart;
    });
  if(spell==std::end(spells))
    return false;

  const auto self = std::static_pointer_cast<daedalus::INpc>(npc.handlePtr());
  const auto other = [&] { return storyActorSlot("OTHER"); };
  const auto number = [&](std::string_view key) { return npcRuleInt(key); };
  const auto enableMagic = [&](std::string_view callback) {
    npc_percenable(self,PERC_ASSESSMAGIC,int(findFunction(callback).ptr));
    };
  const auto playTransition = [&] {
    storyActorSlot("C_BODYSTATECONTAINS.SLF") = self;
    setNpcRuleInt("C_BODYSTATECONTAINS.BODYSTATE",BS_UNCONSCIOUS);
    if(!ActivityDefinitions::bodyStateContains(npc_getbodystate(self),BS_UNCONSCIOUS))
      ai_playanibs(self,spell->victimTransition,BS_UNCONSCIOUS);
    };
  const bool drain = spell->kind==Kind::Drain;
  result = 0;
  if(name==spell->restart) {
    if(npc_getlasthitspellid(self)==number(spell->spellId)) {
      npc_setstatetime(self,0);
      if(drain)
        ai_playani(self,spell->victimTransition);
      }
    return true;
    }
  auto& lastSecond = self->aivar[spell->lastSecond];
  const auto phase = name.substr(spell->state.size());
  if(phase.empty()) {
    enableMagic(spell->restart);
    npc_stopani(self,spell->victimLoop);
    if(spell->kind!=Kind::Inflate) {
      npc_clearaiqueue(self);
      ai_standup(self);
      }
    if(!drain)
      playTransition();
    lastSecond = drain ? 1 : 0;
    if(drain)
      setNpcRuleInt("TEMP_SUCKENERGY_DISTTOPLAYER",npc_getdisttoplayer(self));
    return true;
    }
  if(phase=="_END")
    return true;
  if(phase!="_LOOP")
    return false;

  const auto seconds = npc_getstatetime(self);
  // Drain remembers the original distance to HERO, shared by victims in the script.
  const bool approachedHero = drain && number("TEMP_SUCKENERGY_DISTTOPLAYER")>=int32_t(uint32_t(npc_getdisttoplayer(self))+100u);
  if(approachedHero || seconds>number(spell->duration)) {
    enableMagic("B_ASSESSMAGIC");
    npc_clearaiqueue(self);
    ai_standup(self);
    if(self->guild<int32_t(GIL_SEPERATOR_HUM))
      runDamageReaction();
    else
      npc_settempattitude(self,ATT_HOSTILE);
    result = LOOP_END;
    return true;
    }
  result = LOOP_CONTINUE;
  if(seconds==lastSecond)
    return true;

  std::string_view line;
  if(spell->kind==Kind::Inflate) {
    static constexpr float fatness[] = {1,3,8,12,9,15,18,11,15,13,12,10,8,5,6,4,2,1,1};
    if(seconds>0 && seconds<=int(std::size(fatness)))
      mdl_setmodelfatness(self,fatness[seconds-1]);
    switch(seconds) {
      case 5: line="$Aargh_1"; break;
      case 8: line="$Aargh_2"; break;
      case 14: line="$Aargh_3"; break;
      }
    }
  else if(spell->kind==Kind::Swarm) {
    switch(seconds) {
      case 2: line="$RunAway"; break;
      case 6: line="$Aargh_2"; break;
      case 7: line="$Aargh_3"; break;
      case 8: line="$Aargh_1"; break;
      }
    }
  else if(seconds==0) {
    playTransition();
    wld_playeffect("spellFX_SuckEnergy_BloodFly",self,storyActorSlot("HERO"),0,0,0,0);
    }
  if(!line.empty())
    sayToNpc(self,std::dynamic_pointer_cast<daedalus::INpc>(other()),line);

  lastSecond = npc_getstatetime(self);
  const auto hp = self->attribute[NpcAttribute::hitpoints];
  const auto fullDamage = number(spell->damage);
  magicHurtNpc(std::dynamic_pointer_cast<daedalus::INpc>(other()),self,hp>fullDamage ? fullDamage : hp-1);
  if(drain && hp>fullDamage)
    npc_changeattribute(std::dynamic_pointer_cast<daedalus::INpc>(other()),ATR_HITPOINTS,fullDamage);
  return true;
  }

