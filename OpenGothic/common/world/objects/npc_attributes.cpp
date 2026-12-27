#include "npc.h"

#include <algorithm>
#include "game/rpgvocabulary.h"
#include "game/gamehost.h"
#include "world/world.h"

void Npc::setTalentSkill(Talent t, int32_t lvl) {
  if(t>=TALENT_MAX_G2)
    return;
  talentTableId = owner.npcTalentTables().setSkill(talentTableId,size_t(t),lvl);
  invalidateTalentOverlays(t);
  }

int32_t Npc::talentSkill(Talent t) const {
  return owner.npcTalentTables().skill(talentTableId,size_t(t));
  }

void Npc::setTalentValue(Talent t, int32_t lvl) {
  if(t>=TALENT_MAX_G2)
    return;
  talentTableId = owner.npcTalentTables().setValue(talentTableId,size_t(t),lvl);
  }

int32_t Npc::talentValue(Talent t) const {
  return owner.npcTalentTables().value(talentTableId,size_t(t));
  }

int32_t Npc::hitChance(Talent t) const {
  if(t<NpcRecord::hitchance_count)
    return hnpc->hitchance[t];
  return 0;
  }

bool Npc::isRefuseTalk() const {
  return refuseTalkMilis>=owner.tickCount();
  }

int32_t Npc::mageCycle() const {
  return talentSkill(TALENT_MAGE);
  }

bool Npc::canSneak() const {
  return talentSkill(TALENT_SNEAK)!=0;
  }

void Npc::setRefuseTalkSeconds(int32_t seconds) {
  refuseTalkMilis = owner.tickCount()+uint64_t(std::max(seconds,0))*1000;
  }

int32_t Npc::attribute(Attribute a) const {
  if(a<ATR_MAX)
    return hnpc->attribute[a];
  return 0;
  }

void Npc::changeAttribute(Attribute a, int32_t val, bool allowUnconscious) {
  changeAttribute(a,val,allowUnconscious,false);
  }

void Npc::changeAttribute(Attribute a, int32_t val, bool allowUnconscious, bool fromFarFight) {
  if(a>=ATR_MAX || val==0)
    return;

  if(itemUseFood && itemUseFood->collectingFood && val>0 && (a==ATR_HITPOINTS || a==ATR_MANA)) {
    (a==ATR_HITPOINTS ? itemUseFood->foodHp : itemUseFood->foodMana) += val;
    return;
    }

  if(val<0 && a==ATR_HITPOINTS) {
    if(inTransit() || (isPlayer() && GameHost::inst().isGodMode()))
      return;
    if(isPlayer() && owner.currentCs()!=nullptr)
      return;
    if(isImmortal())
      return;
    if(attribute(ATR_HITPOINTS)>0)
      interruptItemUse("hp loss");
    }

  if(!fromFarFight)
    wakeSociety();
  int32_t nextVal = hnpc->attribute[a] + val;
  if(nextVal<0)
    nextVal=0;
  if(a==ATR_HITPOINTS && nextVal>hnpc->attribute[ATR_HITPOINTSMAX])
    nextVal = hnpc->attribute[ATR_HITPOINTSMAX];
  if(a==ATR_MANA && nextVal>hnpc->attribute[ATR_MANAMAX])
    nextVal = hnpc->attribute[ATR_MANAMAX];
  if(nextVal != hnpc->attribute[a])
    mutableHandle().attribute[a] = nextVal;

  if(val<0)
    invent.invalidateCond(*this);

  if(a==ATR_HITPOINTS) {
    checkHealth(true,allowUnconscious);
    if(aiPolicy==NpcProcessPolicy::AiFar || aiPolicy==NpcProcessPolicy::AiFar2)
      aiState.started = true;
    }
  }

int32_t Npc::protection(Protection p) const {
  if(p<PROT_MAX) {
    if(protectionTableId!=NpcProtectionTables::InvalidId)
      return owner.npcProtectionTables().table(protectionTableId)[p];
    return hnpc->protection[p];
    }
  return 0;
  }

void Npc::changeProtection(Protection p, int32_t val) {
  if(p>=PROT_MAX || protection(p)==val)
    return;
  if(!isSharedRecord()) {
    hnpc->protection[p]=val;
    return;
    }
  NpcProtectionTables::Table tbl;
  for(size_t i=0; i<PROT_MAX; ++i)
    tbl[i] = protection(Protection(i));
  tbl[p] = val;
  bool matchesTemplate = true;
  for(size_t i=0; i<PROT_MAX; ++i) {
    if(tbl[i]!=hnpc->protection[i]) {
      matchesTemplate = false;
      break;
      }
    }
  if(matchesTemplate)
    protectionTableId = NpcProtectionTables::InvalidId;
  else
    protectionTableId = owner.npcProtectionTables().intern(tbl);
  }

uint32_t Npc::instanceSymbol() const {
  return npcInstanceSymbol;
  }

uint32_t Npc::guild() const {
  return std::min(uint32_t(hnpc->guild), owner.guildTraits().count()-1);
  }

bool Npc::isMonster() const {
  return owner.guildTraits().has(guild(),GuildTraits::Monster);
  }

bool Npc::isHuman() const {
  return owner.guildTraits().has(guild(),GuildTraits::Human);
  }

void Npc::setTrueGuild(int32_t g) {
  trGuild = g;
  }

int32_t Npc::trueGuild() const {
  if(trGuild==int32_t(owner.guildTraits().none))
    return hnpc->guild;
  return trGuild;
  }

int32_t Npc::magicCyrcle() const {
  return talentSkill(TALENT_RUNES);
  }

int32_t Npc::level() const {
  return hnpc->level;
  }

int32_t Npc::experience() const {
  return hnpc->exp;
  }

int32_t Npc::experienceNext() const {
  return hnpc->exp_next;
  }

int32_t Npc::learningPoints() const {
  return hnpc->lp;
  }

int32_t Npc::diveTime() const {
  return mvAlgo.diveTime();
  }

void Npc::setAttitude(Attitude att) {
  permAttitude = att;
  }

bool Npc::isFriend() const {
  return hnpc->type==NpcType::G2_FRIEND;
  }

void Npc::setTempAttitude(Attitude att) {
  tmpAttitude = att;
  }
