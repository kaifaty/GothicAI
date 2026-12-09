#include "gamescript.h"

#include "gamescript_programs.h"
#include "world/npcactivityprobe.h"

#include <Tempest/Log>
#include <Tempest/SoundEffect>

#include <cctype>
#include <optional>
#include <sstream>
#include <type_traits>
#include <utility>

#include "basestore.h"
#include "game/definitions/basescripts.h"
#include "game/definitions/gameplaydefinitions.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/spelldefinitions.h"
#include "game/gamesession.h"
#include "game/serialize.h"
#include "game/definitions/scriptvars.h"
#include "game/herodeed.h"
#include "modkit/modhost.h"
#include "modkit/rpg_story.h"
#include "modkit/worldadapter.h"
#include "utils/string_frm.h"
#include "utils/utf8.h"
#include "world/objects/npc.h"
#include "world/objects/item.h"
#include "world/objects/interactive.h"
#include "world/triggers/abstracttrigger.h"
#include "graphics/visualfx.h"
#include "utils/fileutil.h"
#include "commandline.h"
#include "gothic.h"
#include "resources.h"
#include "settings.h"
#include "loadprobe.h"
#include "outputunits.h"
#include "world/simhooks.h"

using namespace Tempest;

template <typename T>
struct ScopeVar final {
  ScopeVar(ScriptVars::Object& slot, const std::shared_ptr<T>& actor)
    : slot(slot), previous(std::exchange(slot,std::static_pointer_cast<NpcInstance>(actor))) {
    }
  ScopeVar(const ScopeVar&)=delete;
  ~ScopeVar() { slot = std::move(previous); }

  ScriptVars::Object& slot;
  ScriptVars::Object previous;
  };

struct ScopeCtx final {
  ScopeCtx(GameScript& script, NpcProcessPolicy pp) : script(script) {
    prev = script.aiProcessPolicy;
    script.aiProcessPolicy = pp;
    }

  ~ScopeCtx() {
    script.aiProcessPolicy = prev;
    }

  GameScript&      script;
  NpcProcessPolicy prev = NpcProcessPolicy::AiNormal;
  };

namespace {
struct ItemActorScope final {
  ItemActorScope(ScriptVars::Object& slot, Npc* actor) : slot(slot), previous(slot) {
    slot=actor!=nullptr ? std::static_pointer_cast<daedalus::INpc>(actor->handlePtr()) : nullptr;
    }
  ItemActorScope(const ItemActorScope&)=delete;
  ~ItemActorScope() { slot=std::move(previous); }

  ScriptVars::Object& slot;
  ScriptVars::Object previous;
  };

struct BennetLookupAudit final {
  explicit BennetLookupAudit(const std::function<void(bool)>& scope) : scope(scope) {
    if(scope)
      scope(true);
    }
  ~BennetLookupAudit() {
    if(scope)
      scope(false);
    }
  const std::function<void(bool)>& scope;
  };
}


bool GameScript::GlobalOutput::output(Npc& npc, std::string_view text) {
  return owner.aiOutput(npc,text,false);
  }

bool GameScript::GlobalOutput::outputSvm(Npc &npc, std::string_view text, std::string_view svm, Npc* target) {
  return owner.aiOutputSvm(npc,text,svm,target,false);
  }

bool GameScript::GlobalOutput::outputOv(Npc &npc, std::string_view text, std::string_view svm, Npc* target) {
  return owner.aiOutputSvm(npc,text,svm,target,true);
  }

bool GameScript::GlobalOutput::printScr(Npc& npc, int time, std::string_view msg, int x, int y, std::string_view font) {
  auto& f = Resources::font(font, Resources::FontType::Normal, 1.0);
  Gothic::inst().onPrintScreen(msg,x,y,time,f);
  return true;
  }

bool GameScript::GlobalOutput::isFinished() {
  return true;
  }

GameScript::GameScript(GameSession& owner) : owner(owner) {
  const auto* catalog = baseNativeCatalog();
  if(catalog==nullptr)
    throw BaseStore::Error("missing native game catalog");
  runtimeState.loadInitial(catalog->initialState);
  runtimeState.declareArchetypes(catalog->identities.npcs);
  runtimeState.declareArchetypes(catalog->identities.items);
  runtimeState.declareArchetypes(catalog->identities.dialogs);
  own.useNativeCatalog(*catalog);
  loadNativeDefinitions(*catalog);
  vmLang = Settings::getI("GAME", "language");
  Gothic::inst().bindNativeGameApi(nativeExternals);
  aiDefaultPipe.reset(new GlobalOutput(*this));
  loadNativeAiStates();
  initCommon();
  loadNativeNpcDeath();
  loadNativeDeathTrophies();
  loadNativeNpcGlobals();
  loadNativeMonsterAttitudes();
  loadNativeWorldEntry();
  loadNativeRoutineExchange();
  bindPreparedInventory();
  loadNativeRoutines();
  loadNativeRoomReaction();
  loadNativeHumanPerceptions();
  loadNativeEquipment();
  loadNativeTalkReaction();
  loadNativeAmbientInfos();
  initBennetOre();
  mobSitSchemes              = std::string(stringSymbol("MOB_SIT"));
  mobLieSchemes              = std::string(stringSymbol("MOB_LIE"));
  mobClimbSchemes            = std::string(stringSymbol("MOB_CLIMB"));
  mobNotInterruptableSchemes = std::string(stringSymbol("MOB_NOTINTERRUPTABLE"));
  initSettings();
  Settings::inst().onSettingsChanged.bind(this,&GameScript::initSettings);
  }

GameScript::~GameScript() {
  Settings::inst().onSettingsChanged.ubind(this,&GameScript::initSettings);
  }

bool GameScript::loadDirectorState(Serialize& fin) {
  return own.load(fin);
  }

ScriptVars::Object* GameScript::ownedInstance(uint32_t id) {
  return std::get_if<ScriptVars::Object>(runtimeState.find(id));
  }

ScriptVars::Object* GameScript::storyOwnedInstance(std::string_view name) {
  return std::get_if<ScriptVars::Object>(runtimeState.find(name));
  }

void GameScript::bindRuntimeVariable(std::string_view name, int32_t& value) {
  runtimeState.bind(name,value);
  }

void GameScript::bindRuntimeVariable(std::string_view name, std::string& value) {
  runtimeState.bind(name,value);
  }

template<class R, class... P>
void GameScript::bindExternal(const std::string& name, R(GameScript::*function)(P...)) {
  const size_t floorId = floorDefer.registerExternal(name,StartupFloor::classify(name));
  const std::function<R(P...)> callback = [this,function,floorId](P... values) {
    if(floorDefer.active())
      floorBarrier(floorId,values...);
    return (this->*function)(values...);
    };
  nativeExternals.insert_or_assign(storygraph::nativeOperationName(name),storygraph::makeNativeExternal(callback));
  }

void GameScript::initCommon() {
  bindExternal("hlp_random",                     &GameScript::hlp_random);
  bindExternal("hlp_isvalidnpc",                 &GameScript::hlp_isvalidnpc);
  bindExternal("hlp_isvaliditem",                &GameScript::hlp_isvaliditem);
  bindExternal("hlp_isitem",                     &GameScript::hlp_isitem);
  bindExternal("hlp_getnpc",                     &GameScript::hlp_getnpc);
  bindExternal("hlp_getinstanceid",              &GameScript::hlp_getinstanceid);

  bindExternal("wld_insertnpc",                  &GameScript::wld_insertnpc);
  bindExternal("wld_removenpc",                  &GameScript::wld_removenpc);
  bindExternal("wld_insertitem",                 &GameScript::wld_insertitem);
  bindExternal("wld_settime",                    &GameScript::wld_settime);
  bindExternal("wld_getday",                     &GameScript::wld_getday);
  bindExternal("wld_playeffect",                 &GameScript::wld_playeffect);
  bindExternal("wld_stopeffect",                 &GameScript::wld_stopeffect);
  bindExternal("wld_getplayerportalguild",       &GameScript::wld_getplayerportalguild);
  bindExternal("wld_getformerplayerportalguild", &GameScript::wld_getformerplayerportalguild);
  bindExternal("wld_setguildattitude",           &GameScript::wld_setguildattitude);
  bindExternal("wld_getguildattitude",           &GameScript::wld_getguildattitude);
  bindExternal("wld_exchangeguildattitudes",     &GameScript::wld_exchangeguildattitudes);
  bindExternal("wld_istime",                     &GameScript::wld_istime);
  bindExternal("wld_isfpavailable",              &GameScript::wld_isfpavailable);
  bindExternal("wld_isnextfpavailable",          &GameScript::wld_isnextfpavailable);
  bindExternal("wld_ismobavailable",             &GameScript::wld_ismobavailable);
  bindExternal("wld_setmobroutine",              &GameScript::wld_setmobroutine);
  bindExternal("wld_getmobstate",                &GameScript::wld_getmobstate);
  bindExternal("wld_assignroomtoguild",          &GameScript::wld_assignroomtoguild);
  bindExternal("wld_detectnpc",                  &GameScript::wld_detectnpc);
  bindExternal("wld_detectnpcex",                &GameScript::wld_detectnpcex);
  bindExternal("wld_detectitem",                 &GameScript::wld_detectitem);
  bindExternal("wld_spawnnpcrange",              &GameScript::wld_spawnnpcrange);
  bindExternal("wld_sendtrigger",                &GameScript::wld_sendtrigger);
  bindExternal("wld_senduntrigger",              &GameScript::wld_senduntrigger);
  bindExternal("wld_israining",                  &GameScript::wld_israining);

  bindExternal("mdl_setvisual",                  &GameScript::mdl_setvisual);
  bindExternal("mdl_setvisualbody",              &GameScript::mdl_setvisualbody);
  bindExternal("mdl_setmodelfatness",            &GameScript::mdl_setmodelfatness);
  bindExternal("mdl_applyoverlaymds",            &GameScript::mdl_applyoverlaymds);
  bindExternal("mdl_applyoverlaymdstimed",       &GameScript::mdl_applyoverlaymdstimed);
  bindExternal("mdl_removeoverlaymds",           &GameScript::mdl_removeoverlaymds);
  bindExternal("mdl_setmodelscale",              &GameScript::mdl_setmodelscale);
  bindExternal("mdl_startfaceani",               &GameScript::mdl_startfaceani);
  bindExternal("mdl_applyrandomani",             &GameScript::mdl_applyrandomani);
  bindExternal("mdl_applyrandomanifreq",         &GameScript::mdl_applyrandomanifreq);
  bindExternal("mdl_applyrandomfaceani",         &GameScript::mdl_applyrandomfaceani);

  bindExternal("npc_settofightmode",             &GameScript::npc_settofightmode);
  bindExternal("npc_settofistmode",              &GameScript::npc_settofistmode);
  bindExternal("npc_isinstate",                  &GameScript::npc_isinstate);
  bindExternal("npc_isinroutine",                &GameScript::npc_isinroutine);
  bindExternal("npc_wasinstate",                 &GameScript::npc_wasinstate);
  bindExternal("npc_getdisttowp",                &GameScript::npc_getdisttowp);
  bindExternal("npc_exchangeroutine",            &GameScript::npc_exchangeroutine);
  bindExternal("npc_isdead",                     &GameScript::npc_isdead);
  bindExternal("npc_knowsinfo",                  &GameScript::npc_knowsinfo);
  bindExternal("npc_settalentskill",             &GameScript::npc_settalentskill);
  bindExternal("npc_gettalentskill",             &GameScript::npc_gettalentskill);
  bindExternal("npc_settalentvalue",             &GameScript::npc_settalentvalue);
  bindExternal("npc_gettalentvalue",             &GameScript::npc_gettalentvalue);
  bindExternal("npc_setrefusetalk",              &GameScript::npc_setrefusetalk);
  bindExternal("npc_refusetalk",                 &GameScript::npc_refusetalk);
  bindExternal("npc_hasitems",                   &GameScript::npc_hasitems);
  bindExternal("npc_hasspell",                   &GameScript::npc_hasspell);
  bindExternal("npc_getinvitem",                 &GameScript::npc_getinvitem);
  bindExternal("npc_getinvitembyslot",           &GameScript::npc_getinvitembyslot);
  bindExternal("npc_removeinvitem",              &GameScript::npc_removeinvitem);
  bindExternal("npc_removeinvitems",             &GameScript::npc_removeinvitems);
  bindExternal("npc_getbodystate",               &GameScript::npc_getbodystate);
  bindExternal("npc_getlookattarget",            &GameScript::npc_getlookattarget);
  bindExternal("npc_getdisttonpc",               &GameScript::npc_getdisttonpc);
  bindExternal("npc_hasequippedarmor",           &GameScript::npc_hasequippedarmor);
  bindExternal("npc_setperctime",                &GameScript::npc_setperctime);
  bindExternal("npc_percenable",                 &GameScript::npc_percenable);
  bindExternal("npc_percdisable",                &GameScript::npc_percdisable);
  bindExternal("npc_getnearestwp",               &GameScript::npc_getnearestwp);
  bindExternal("npc_getnextwp",                  &GameScript::npc_getnextwp);
  bindExternal("npc_clearaiqueue",               &GameScript::npc_clearaiqueue);
  bindExternal("npc_isplayer",                   &GameScript::npc_isplayer);
  bindExternal("npc_getstatetime",               &GameScript::npc_getstatetime);
  bindExternal("npc_setstatetime",               &GameScript::npc_setstatetime);
  bindExternal("npc_changeattribute",            &GameScript::npc_changeattribute);
  bindExternal("npc_isonfp",                     &GameScript::npc_isonfp);
  bindExternal("npc_getheighttonpc",             &GameScript::npc_getheighttonpc);
  bindExternal("npc_getequippedmeleeweapon",     &GameScript::npc_getequippedmeleeweapon);
  bindExternal("npc_getequippedrangedweapon",    &GameScript::npc_getequippedrangedweapon);
  bindExternal("npc_getequippedarmor",           &GameScript::npc_getequippedarmor);
  bindExternal("npc_canseenpc",                  &GameScript::npc_canseenpc);
  bindExternal("npc_canseenpcfreelos",           &GameScript::npc_canseenpcfreelos);
  bindExternal("npc_canseeitem",                 &GameScript::npc_canseeitem);
  bindExternal("npc_hasequippedweapon",          &GameScript::npc_hasequippedweapon);
  bindExternal("npc_hasequippedmeleeweapon",     &GameScript::npc_hasequippedmeleeweapon);
  bindExternal("npc_hasequippedrangedweapon",    &GameScript::npc_hasequippedrangedweapon);
  bindExternal("npc_getactivespell",             &GameScript::npc_getactivespell);
  bindExternal("npc_getactivespellisscroll",     &GameScript::npc_getactivespellisscroll);
  bindExternal("npc_getactivespellcat",          &GameScript::npc_getactivespellcat);
  bindExternal("npc_setactivespellinfo",         &GameScript::npc_setactivespellinfo);
  bindExternal("npc_getactivespelllevel",        &GameScript::npc_getactivespelllevel);
  bindExternal("npc_isinfightmode",              &GameScript::npc_isinfightmode);
  bindExternal("npc_settarget",                  &GameScript::npc_settarget);
  bindExternal("npc_gettarget",                  &GameScript::npc_gettarget);
  bindExternal("npc_getnexttarget",              &GameScript::npc_getnexttarget);
  bindExternal("npc_sendpassiveperc",            &GameScript::npc_sendpassiveperc);
  bindExternal("npc_sendsingleperc",             &GameScript::npc_sendsingleperc);
  bindExternal("npc_checkinfo",                  &GameScript::npc_checkinfo);
  bindExternal("npc_getportalguild",             &GameScript::npc_getportalguild);
  bindExternal("npc_isinplayersroom",            &GameScript::npc_isinplayersroom);
  bindExternal("npc_getreadiedweapon",           &GameScript::npc_getreadiedweapon);
  bindExternal("npc_hasreadiedweapon",           &GameScript::npc_hasreadiedweapon);
  bindExternal("npc_hasreadiedmeleeweapon",      &GameScript::npc_hasreadiedmeleeweapon);
  bindExternal("npc_hasreadiedrangedweapon",     &GameScript::npc_hasreadiedrangedweapon);
  bindExternal("npc_hasrangedweaponwithammo",    &GameScript::npc_hasrangedweaponwithammo);
  bindExternal("npc_isdrawingspell",             &GameScript::npc_isdrawingspell);
  bindExternal("npc_isdrawingweapon",            &GameScript::npc_isdrawingweapon);
  bindExternal("npc_perceiveall",                &GameScript::npc_perceiveall);
  bindExternal("npc_stopani",                    &GameScript::npc_stopani);
  bindExternal("npc_settrueguild",               &GameScript::npc_settrueguild);
  bindExternal("npc_gettrueguild",               &GameScript::npc_gettrueguild);
  bindExternal("npc_clearinventory",             &GameScript::npc_clearinventory);
  bindExternal("npc_getattitude",                &GameScript::npc_getattitude);
  bindExternal("npc_getpermattitude",            &GameScript::npc_getpermattitude);
  bindExternal("npc_setattitude",                &GameScript::npc_setattitude);
  bindExternal("npc_settempattitude",            &GameScript::npc_settempattitude);
  bindExternal("npc_hasbodyflag",                &GameScript::npc_hasbodyflag);
  bindExternal("npc_getlasthitspellid",          &GameScript::npc_getlasthitspellid);
  bindExternal("npc_getlasthitspellcat",         &GameScript::npc_getlasthitspellcat);
  bindExternal("npc_playani",                    &GameScript::npc_playani);
  bindExternal("npc_isdetectedmobownedbynpc",    &GameScript::npc_isdetectedmobownedbynpc);
  bindExternal("npc_getdetectedmob",             &GameScript::npc_getdetectedmob);
  bindExternal("npc_isdetectedmobownedbyguild",  &GameScript::npc_isdetectedmobownedbyguild);
  bindExternal("npc_ownedbynpc",                 &GameScript::npc_ownedbynpc);
  bindExternal("npc_canseesource",               &GameScript::npc_canseesource);
  bindExternal("npc_isincutscene",               &GameScript::npc_isincutscene);
  bindExternal("npc_getdisttoitem",              &GameScript::npc_getdisttoitem);
  bindExternal("npc_getheighttoitem",            &GameScript::npc_getheighttoitem);
  bindExternal("npc_getdisttoplayer",            &GameScript::npc_getdisttoplayer);

  bindExternal("ai_output",                      &GameScript::ai_output);
  bindExternal("ai_stopprocessinfos",            &GameScript::ai_stopprocessinfos);
  bindExternal("ai_processinfos",                &GameScript::ai_processinfos);
  bindExternal("ai_standup",                     &GameScript::ai_standup);
  bindExternal("ai_standupquick",                &GameScript::ai_standupquick);
  bindExternal("ai_continueroutine",             &GameScript::ai_continueroutine);
  bindExternal("ai_stoplookat",                  &GameScript::ai_stoplookat);
  bindExternal("ai_lookat",                      &GameScript::ai_lookat);
  bindExternal("ai_lookatnpc",                   &GameScript::ai_lookatnpc);
  bindExternal("ai_removeweapon",                &GameScript::ai_removeweapon);
  bindExternal("ai_unreadyspell",                &GameScript::ai_unreadyspell);
  bindExternal("ai_turnaway",                    &GameScript::ai_turnaway);
  bindExternal("ai_turntonpc",                   &GameScript::ai_turntonpc);
  bindExternal("ai_whirlaround",                 &GameScript::ai_whirlaround);
  bindExternal("ai_outputsvm",                   &GameScript::ai_outputsvm);
  bindExternal("ai_outputsvm_overlay",           &GameScript::ai_outputsvm_overlay);
  bindExternal("ai_startstate",                  &GameScript::ai_startstate);
  bindExternal("ai_playani",                     &GameScript::ai_playani);
  bindExternal("ai_stopfx",                      &GameScript::ai_stopfx);
  bindExternal("ai_setwalkmode",                 &GameScript::ai_setwalkmode);
  bindExternal("ai_wait",                        &GameScript::ai_wait);
  bindExternal("ai_waitms",                      &GameScript::ai_waitms);
  bindExternal("ai_aligntowp",                   &GameScript::ai_aligntowp);
  bindExternal("ai_gotowp",                      &GameScript::ai_gotowp);
  bindExternal("ai_gotofp",                      &GameScript::ai_gotofp);
  bindExternal("ai_playanibs",                   &GameScript::ai_playanibs);
  bindExternal("ai_equiparmor",                  &GameScript::ai_equiparmor);
  bindExternal("ai_equipbestarmor",              &GameScript::ai_equipbestarmor);
  bindExternal("ai_equipbestmeleeweapon",        &GameScript::ai_equipbestmeleeweapon);
  bindExternal("ai_equipbestrangedweapon",       &GameScript::ai_equipbestrangedweapon);
  bindExternal("ai_usemob",                      &GameScript::ai_usemob);
  bindExternal("ai_teleport",                    &GameScript::ai_teleport);
  bindExternal("ai_stoppointat",                 &GameScript::ai_stoppointat);
  bindExternal("ai_drawweapon",                  &GameScript::ai_drawweapon);
  bindExternal("ai_readymeleeweapon",            &GameScript::ai_readymeleeweapon);
  bindExternal("ai_readyrangedweapon",           &GameScript::ai_readyrangedweapon);
  bindExternal("ai_readyspell",                  &GameScript::ai_readyspell);
  bindExternal("ai_attack",                      &GameScript::ai_attack);
  bindExternal("ai_flee",                        &GameScript::ai_flee);
  bindExternal("ai_dodge",                       &GameScript::ai_dodge);
  bindExternal("ai_unequipweapons",              &GameScript::ai_unequipweapons);
  bindExternal("ai_unequiparmor",                &GameScript::ai_unequiparmor);
  bindExternal("ai_gotonpc",                     &GameScript::ai_gotonpc);
  bindExternal("ai_gotonextfp",                  &GameScript::ai_gotonextfp);
  bindExternal("ai_aligntofp",                   &GameScript::ai_aligntofp);
  bindExternal("ai_useitem",                     &GameScript::ai_useitem);
  bindExternal("ai_useitemtostate",              &GameScript::ai_useitemtostate);
  bindExternal("ai_setnpcstostate",              &GameScript::ai_setnpcstostate);
  bindExternal("ai_finishingmove",               &GameScript::ai_finishingmove);
  bindExternal("ai_takeitem",                    &GameScript::ai_takeitem);
  bindExternal("ai_gotoitem",                    &GameScript::ai_gotoitem);
  bindExternal("ai_pointat",                     &GameScript::ai_pointat);
  bindExternal("ai_pointatnpc",                  &GameScript::ai_pointatnpc);

  bindExternal("mob_hasitems",                   &GameScript::mob_hasitems);
  bindExternal("ai_printscreen",                 &GameScript::ai_printscreen);

  bindExternal("ta_min",                         &GameScript::ta_min);

  bindExternal("log_createtopic",                &GameScript::log_createtopic);
  bindExternal("log_settopicstatus",             &GameScript::log_settopicstatus);
  bindExternal("log_addentry",                   &GameScript::log_addentry);

  bindExternal("equipitem",                      &GameScript::equipitem);
  bindExternal("createinvitem",                  &GameScript::createinvitem);
  bindExternal("createinvitems",                 &GameScript::createinvitems);

  bindExternal("perc_setrange",                  &GameScript::perc_setrange);

  bindExternal("info_addchoice",                 &GameScript::info_addchoice);
  bindExternal("info_clearchoices",              &GameScript::info_clearchoices);
  bindExternal("infomanager_hasfinished",        &GameScript::infomanager_hasfinished);

  bindExternal("snd_play",                       &GameScript::snd_play);
  bindExternal("snd_play3d",                     &GameScript::snd_play3d);

  bindExternal("game_initgerman",                &GameScript::game_initgerman);
  bindExternal("game_initenglish",               &GameScript::game_initenglish);

  bindExternal("exitsession",                    &GameScript::exitsession);

  const auto* catalog = baseNativeCatalog();
  const auto gameplay = GameplayDefinitions::load(Resources::baseDir(),catalog->profile->gameSha256);
  if(!gameplay)
    throw BaseStore::Error("native base is missing gameplay definitions");
  spells = std::make_unique<SpellDefinitions>(*gameplay);
  svm    = std::make_unique<SvmDefinitions>(gameplay);
  cFocusNorm  = gameplay->focus("FOCUS_NORMAL");
  cFocusMelee = gameplay->focus("FOCUS_MELEE");
  cFocusRange = gameplay->focus("FOCUS_RANGED");
  cFocusMage  = gameplay->focus("FOCUS_MAGIC");

  ZS_Dead              = aiState(findSymbolIndex("ZS_Dead")).funcIni;
  ZS_Unconscious       = aiState(findSymbolIndex("ZS_Unconscious")).funcIni;
  ZS_Talk              = aiState(findSymbolIndex("ZS_Talk")).funcIni;
  ZS_Attack            = aiState(findSymbolIndex("ZS_Attack")).funcIni;
  ZS_MM_Attack         = aiState(findSymbolIndex("ZS_MM_Attack")).funcIni;

  const auto constant = [&]<class T>(std::string_view name) -> const std::vector<T>& {
    const auto* entry = NativeBaseCatalog::findConstant(*catalog,name);
    const auto* values = entry==nullptr ? nullptr : std::get_if<std::vector<T>>(&entry->values);
    if(values==nullptr || values->empty())
      throw BaseStore::Error("missing native gameplay constant " + std::string(name));
    return *values;
    };
  spellFxInstanceNames = constant.template operator()<std::string>("SPELLFXINSTANCENAMES");
  spellFxAniLetters = constant.template operator()<std::string>("SPELLFXANILETTERS");
  goldInstance = findItemInstance(constant.template operator()<std::string>("TRADE_CURRENCY_INSTANCE").front()).value();
  lockPickInstance = findItemInstance("ITKE_LOCKPICK").value();
  goldTxt = createItemForQuery(goldInstance)->name;
  tradeValMult = constant.template operator()<float>("TRADE_VALUE_MULTIPLIER").front();
  viewTimePerChar = constant.template operator()<float>("VIEW_TIME_PER_CHAR").front();
  if(viewTimePerChar<=0.f)
    viewTimePerChar = 550.f;
  rangedChanceMin = constant.template operator()<float>("RANGED_CHANCE_MINDIST").front();
  rangedChanceMax = constant.template operator()<float>("RANGED_CHANCE_MAXDIST").front();
  gilCount = size_t(constant.template operator()<int32_t>("GIL_MAX").front());
  gilTblSize = size_t(std::sqrt(constant.template operator()<int32_t>("TAB_ANZAHL").front()));
  if(gilTblSize>gilCount)
    throw BaseStore::Error("guild table exceeds native guild count");
  gilAttitudes.resize(gilCount*gilCount,ATT_HOSTILE);
  wld_exchangeguildattitudes("GIL_ATTITUDES");

  cGuildVal = std::make_shared<GuildRecord>(gameplay->guild());
  {
    for(size_t i=0;i<Guild::GIL_PUBLIC;++i){
      cGuildVal->water_depth_knee   [i]=cGuildVal->water_depth_knee   [Guild::GIL_HUMAN];
      cGuildVal->water_depth_chest  [i]=cGuildVal->water_depth_chest  [Guild::GIL_HUMAN];
      cGuildVal->jumpup_height      [i]=cGuildVal->jumpup_height      [Guild::GIL_HUMAN];
      cGuildVal->swim_time          [i]=cGuildVal->swim_time          [Guild::GIL_HUMAN];
      cGuildVal->dive_time          [i]=cGuildVal->dive_time          [Guild::GIL_HUMAN];
      cGuildVal->step_height        [i]=cGuildVal->step_height        [Guild::GIL_HUMAN];
      cGuildVal->jumplow_height     [i]=cGuildVal->jumplow_height     [Guild::GIL_HUMAN];
      cGuildVal->jumpmid_height     [i]=cGuildVal->jumpmid_height     [Guild::GIL_HUMAN];
      cGuildVal->slide_angle        [i]=cGuildVal->slide_angle        [Guild::GIL_HUMAN];
      cGuildVal->slide_angle2       [i]=cGuildVal->slide_angle2       [Guild::GIL_HUMAN];
      cGuildVal->disable_autoroll   [i]=cGuildVal->disable_autoroll   [Guild::GIL_HUMAN];
      cGuildVal->surface_align      [i]=cGuildVal->surface_align      [Guild::GIL_HUMAN];
      cGuildVal->climb_heading_angle[i]=cGuildVal->climb_heading_angle[Guild::GIL_HUMAN];
      cGuildVal->climb_horiz_angle  [i]=cGuildVal->climb_horiz_angle  [Guild::GIL_HUMAN];
      cGuildVal->climb_ground_angle [i]=cGuildVal->climb_ground_angle [Guild::GIL_HUMAN];
      cGuildVal->fight_range_base   [i]=cGuildVal->fight_range_base   [Guild::GIL_HUMAN];
      cGuildVal->fight_range_fist   [i]=cGuildVal->fight_range_fist   [Guild::GIL_HUMAN];
      cGuildVal->fight_range_g      [i]=cGuildVal->fight_range_g      [Guild::GIL_HUMAN];
      cGuildVal->fight_range_1hs    [i]=cGuildVal->fight_range_1hs    [Guild::GIL_HUMAN];
      cGuildVal->fight_range_1ha    [i]=cGuildVal->fight_range_1ha    [Guild::GIL_HUMAN];
      cGuildVal->fight_range_2hs    [i]=cGuildVal->fight_range_2hs    [Guild::GIL_HUMAN];
      cGuildVal->fight_range_2ha    [i]=cGuildVal->fight_range_2ha    [Guild::GIL_HUMAN];
      cGuildVal->falldown_height    [i]=cGuildVal->falldown_height    [Guild::GIL_HUMAN];
      cGuildVal->falldown_damage    [i]=cGuildVal->falldown_damage    [Guild::GIL_HUMAN];
      cGuildVal->blood_disabled     [i]=cGuildVal->blood_disabled     [Guild::GIL_HUMAN];
      cGuildVal->blood_max_distance [i]=cGuildVal->blood_max_distance [Guild::GIL_HUMAN];
      cGuildVal->blood_amount       [i]=cGuildVal->blood_amount       [Guild::GIL_HUMAN];
      cGuildVal->blood_flow         [i]=cGuildVal->blood_flow         [Guild::GIL_HUMAN];
      cGuildVal->blood_emitter      [i]=cGuildVal->blood_emitter      [Guild::GIL_HUMAN];
      cGuildVal->blood_texture      [i]=cGuildVal->blood_texture      [Guild::GIL_HUMAN];
      cGuildVal->turn_speed         [i]=cGuildVal->turn_speed         [Guild::GIL_HUMAN];
      }
    }

  baselineGuildVal = *cGuildVal;
  initG2DefaultRules();
  }

void GameScript::initSettings() {
  auto lang = Settings::getI("GAME", "language");
  if(vmLang!=lang) {
    vmLang = lang;
    if(svm)
      svm->setContentRegistry(owner.contentRegistry().isFrozen() ? &owner.contentRegistry() : nullptr, activeLocaleCode());
    initDialogs();
    }
  }

void GameScript::initDialogs() {
  loadDialogOU();
  dialogsInfo.clear();
  readDialogInfos();
  if(owner.contentRegistry().isFrozen())
    refreshPatchedDialogs(owner.contentRegistry());
  }

void GameScript::loadDialogOU() {
  // Based on https://github.com/auronen/Gothic-2-localization mod,
  // at least in G2 .BIN should have a priority
  const std::string prefix = std::string(Gothic::inst().defaultOutputUnits());
  const std::array<std::string,2> names = {prefix + ".BIN", prefix + ".DAT"};

  for(auto& OU:names) {
    if(loadBaseOutputUnits(OU,vmLang,dialogs)) {
      dialogNames = OutputUnits::indexNames(dialogs);
      return;
      }
    }
  Log::e("none of Zen-files for OU could be loaded");
  }

std::optional<uint32_t> GameScript::npcTemplateId(uint32_t instance) const {
  const auto* catalog = baseNativeCatalog();
  if(catalog==nullptr)
    return std::nullopt;
  if(const auto* director = own.find(instance); director!=nullptr && director->kind==OwnSymbols::Kind::Npc) {
    if(const auto* model = NativeBaseCatalog::findIdentity(catalog->identities.npcs,director->like))
      return model->id;
    return std::nullopt;
    }
  if(NativeBaseCatalog::findIdentity(catalog->identities.npcs,instance)!=nullptr)
    return instance;
  return std::nullopt;
  }

void GameScript::saveQuests(Serialize &fout) {
  quests.save(fout);
  fout.write(uint32_t(dlgKnownInfos.size()));
  for(auto& i:dlgKnownInfos)
    fout.write(uint32_t(i.first),uint32_t(i.second));

  fout.write(gilAttitudes);
  }

void GameScript::loadQuests(Serialize& fin) {
  quests.load(fin,owner.modHost().stateStore());
  uint32_t sz=0;
  fin.read(sz);
  for(size_t i=0;i<sz;++i){
    uint32_t f=0,s=0;
    fin.read(f,s);
    dlgKnownInfos.insert(std::make_pair(f,s));
    }

  std::vector<int32_t> savedAtts;
  fin.read(savedAtts);
  if(!rpgGuildTable.isStandaloneDefaults()) {
    rpgGuildTable.reconcileLoadedAttitudes(savedAtts);
    gilAttitudes = rpgGuildTable.attitudes();
    } else if(savedAtts.size()==gilCount*gilCount) {
    gilAttitudes = std::move(savedAtts);
    } else if(!savedAtts.empty()) {
    const size_t savedSide = size_t(std::lround(std::sqrt(double(savedAtts.size()))));
    if(savedSide>0 && savedSide*savedSide==savedAtts.size()) {
      const size_t rows = std::min(savedSide, gilCount);
      for(size_t r=0; r<rows; ++r)
        std::copy_n(savedAtts.data()+r*savedSide, rows, gilAttitudes.data()+r*gilCount);
      }
    }
  }

void GameScript::saveVar(Serialize &fout) {
  std::vector<ScriptVars::Row> rows;
  for(const auto& [id,slot] : runtimeState.slots()) {
    auto value = stateValue(slot);
    if(!std::holds_alternative<std::monostate>(value))
      rows.push_back({id,std::move(value)});
    }
  fout.write(uint32_t(rows.size()));
  for(const auto& row : rows)
    ScriptVars::writeRow(fout,row);
  }

void GameScript::loadVar(Serialize &fin) {
  uint32_t count = 0;
  fin.read(count);
  for(uint32_t i=0; i<count; ++i) {
    const auto row = ScriptVars::readRow(fin);
    auto* slot = runtimeState.find(row.id);
    if(slot==nullptr)
      throw BaseStore::Error("Unknown runtime field ID in save: "+std::to_string(row.id));
    std::visit([&](auto& value) {
      using T = std::decay_t<decltype(value)>;
      if constexpr(std::is_same_v<T,ScriptVars::Object>) {
        const auto* ref = std::get_if<ScriptVars::Reference>(&row.value);
        if(ref==nullptr)
          throw std::runtime_error("Invalid object binding in save");
        switch(ref->kind) {
          case ScriptVars::ReferenceKind::Npc: {
            const auto* npc = world().npcById(ref->object);
            value = npc ? std::static_pointer_cast<daedalus::INpc>(npc->handlePtr()) : nullptr;
            break;
            }
          case ScriptVars::ReferenceKind::WorldItem: {
            auto* item = world().itmById(ref->object);
            value = item ? std::static_pointer_cast<daedalus::IItem>(item->handlePtr()) : nullptr;
            break;
            }
          case ScriptVars::ReferenceKind::InventoryItem: {
            const auto* npc = world().npcById(ref->object);
            auto* item = npc ? npc->inventory().itemByIndex(ref->item) : nullptr;
            value = item ? std::static_pointer_cast<daedalus::IItem>(item->handlePtr()) : nullptr;
            break;
            }
          case ScriptVars::ReferenceKind::None:
            value.reset();
            break;
          }
        } else {
        using Field = typename decltype(value.values)::value_type;
        const auto* saved = std::get_if<std::vector<Field>>(&row.value);
        if(saved==nullptr || saved->size()!=value.values.size())
          throw std::runtime_error("Invalid value binding in save");
        std::copy(saved->begin(),saved->end(),value.values.begin());
        }
      },*slot);
    }
  }

void GameScript::savePerc(Serialize& fout) {
  fout.write(uint32_t(PERC_Count));
  for(size_t i=0; i<PERC_Count; ++i) {
    fout.write(perceptionRanges.range[i]);
    }
  }

void GameScript::loadPerc(Serialize& fin) {
  uint32_t count = 0;
  fin.read(count);
  if(count!=PERC_Count) {
    initPerceptions();
    return;
    }
  for(size_t i=0; i<PERC_Count; ++i)
    fin.read(perceptionRanges.range[i]);
  }

void GameScript::resetVarPointers() {
  for(auto& [id,slot] : runtimeState.slots()) {
    auto* object = std::get_if<ScriptVars::Object>(&slot);
    if(object!=nullptr && *object!=nullptr &&
       ((*object)->instance_type()==&typeid(daedalus::INpc) || (*object)->instance_type()==&typeid(daedalus::IItem)))
      object->reset();
    }
  }

const QuestLog& GameScript::questLog() const {
  return quests;
  }

void GameScript::syncModQuest(const modkit::QuestRuntimeState& quest, std::string_view newEntry) {
  const auto sec = (quest.section == modkit::QuestSection::Note) ? QuestLog::Note : QuestLog::Mission;
  quests.add(quest.title, sec);
  QuestLog::Status st = QuestLog::Status::Running;
  switch(quest.status) {
    case modkit::QuestStatus::None:
    case modkit::QuestStatus::Running:  st = QuestLog::Status::Running;  break;
    case modkit::QuestStatus::Success:  st = QuestLog::Status::Success;  break;
    case modkit::QuestStatus::Failed:   st = QuestLog::Status::Failed;   break;
    case modkit::QuestStatus::Obsolete: st = QuestLog::Status::Obsolete; break;
    }
  quests.setStatus(quest.title, st);
  if(!newEntry.empty())
    quests.addEntry(quest.title, newEntry);
  }

ScriptVars::Value GameScript::stateValue(const ScriptVars::Slot& slot) {
  return std::visit([&](const auto& value) -> ScriptVars::Value {
    using T = std::decay_t<decltype(value)>;
    if constexpr(std::is_same_v<T,ScriptVars::Object>) {
      const auto ref = stateReference(value);
      if(ref.kind==ScriptVars::ReferenceKind::None)
        return {};
      return ref;
      } else {
      using Field = typename decltype(value.values)::value_type;
      return std::vector<Field>(value.values.begin(),value.values.end());
      }
    },slot);
  }

ScriptVars::Reference GameScript::stateReference(const ScriptVars::Object& object) {
  using Kind = ScriptVars::ReferenceKind;
  if(object==nullptr)
    return {};
  if(object->instance_type()==&typeid(daedalus::INpc))
    return {Kind::Npc,world().npcId(static_cast<const Npc*>(object->user_ptr))};
  if(object->instance_type()!=&typeid(daedalus::IItem))
    return {};
  const auto* item = static_cast<const daedalus::IItem*>(object.get());
  const auto id = world().itmId(static_cast<const ItemRecord*>(item));
  if(id!=uint32_t(-1))
    return {Kind::WorldItem,id};
  for(uint32_t ownerId=0; ownerId<world().npcCount(); ++ownerId) {
    if(const auto* npc=world().npcById(ownerId)) {
      const auto& inv = npc->inventory();
      const auto index = inv.indexOf(static_cast<const Item*>(item->user_ptr));
      const auto* owned = inv.itemByIndex(index);
      if(owned!=nullptr && &owned->handle()==static_cast<const ItemRecord*>(item))
        return {Kind::InventoryItem,ownerId,index};
      }
    }
  return {};
  }

void GameScript::fixNpcPosition(Npc& npc, float angle0, float distBias) {
  LoadProbe::Startup::Detail::Scope detail("fix_position");
  auto& dyn  = *world().physic();
  auto  pos0 = npc.position();

  if(!npc.hasCollision()) {
    auto ray = dyn.ray(pos0+Vec3(0,100,0), pos0+Vec3(0,-200,0));
    if(ray.hasCol && std::abs(pos0.y-ray.v.y) < 10.f) {
      npc.updateTransform();
      return;
      }
    }

  for(int r = 0; r<=800; r+=20) {
    for(int ang = 0; ang<360; ang+=30) {
      float a = float((float(ang)+angle0)*M_PI/180.0);
      float d = float(r)+distBias;
      auto  p = pos0+Vec3(std::cos(a)*d, 0, std::sin(a)*d);

      auto ray = dyn.ray(p+Vec3(0,100,0), p+Vec3(0,-1000,0));
      detail.work();
      if(!ray.hasCol)
        continue;
      p.y = ray.v.y;
      npc.setPosition(p);
      if(!npc.hasCollision()) {
        npc.updateTransform();
        return;
        }
      if(d==0) {
        // no need to loop multiple angles, with R of zero
        break;
        }
      }
    }

  // npc.setPosition(pos0);
  }

// Not findNpc: a script may pass a stale instance, which the external itself rejects.
void GameScript::floorArg(Npc** args, size_t& count, const std::shared_ptr<daedalus::INpc>& v) {
  if(v!=nullptr && v->user_ptr!=nullptr)
    args[count++] = reinterpret_cast<Npc*>(v->user_ptr);
  }

void GameScript::floorArg(Npc** args, size_t& count, const std::shared_ptr<daedalus::DaedalusInstance>& v) {
  auto h = dynamic_cast<daedalus::INpc*>(v.get());
  if(h!=nullptr && h->user_ptr!=nullptr)
    args[count++] = reinterpret_cast<Npc*>(h->user_ptr);
  }

const World &GameScript::world() const {
  return *owner.world();
  }

World &GameScript::world() {
  return *owner.world();
  }

void GameScript::storeItem(Item* item) {
  storyActorSlot("ITEM") = item!=nullptr ? std::static_pointer_cast<ItemInstance>(item->handlePtr()) : nullptr;
  }

size_t GameScript::findSymbolIndex(std::string_view name) {
  if(name.find(':')!=std::string_view::npos) {
    if(const auto modId = owner.contentRegistry().runtimeIdOfItem(name))
      return size_t(*modId);
    if(const auto npcId = owner.contentRegistry().runtimeIdOfNpc(name))
      return size_t(*npcId);
    }
  if(const auto id = storySymbolIndex(name))
    return uint32_t(*id);
  return size_t(-1);
  }

const SpellRecord& GameScript::spellDesc(int32_t splId) {
  if(owner.contentRegistry().findSpellByRuntimeId(splId) != nullptr)
    return spellRuntime.spellDesc(splId, activeSpellRegistry());
  auto& tag = spellFxInstanceNames.at(uint16_t(splId));
  return spells->find(tag);
  }

const VisualFx* GameScript::spellVfx(int32_t splId) {
  if(const auto* def = owner.contentRegistry().findSpellByRuntimeId(splId)) {
    if(const auto* vfx = modkit::SpellRuntime::spellVfx(splId, activeSpellRegistry()))
      return vfx;
    if(def->runtimeId >= modkit::ContentRegistry::ModSpellIdBase || def->ownerMod != "base_gothic")
      return nullptr;
    }
  if(splId < 0 || size_t(splId) >= spellFxInstanceNames.size())
    return nullptr;
  auto& tag = spellFxInstanceNames.at(uint16_t(splId));
  string_frm name("spellFX_",tag);
  return Gothic::inst().loadVisualFx(name);
  }

GameScript::PhysicalSpell GameScript::physicalSpell(int32_t splId) const {
  if(owner.contentRegistry().findSpellByRuntimeId(splId) != nullptr)
    return modkit::SpellRuntime::physicalSpell(splId, activeSpellRegistry());
  if(splId<0 || size_t(splId)>=spellFxInstanceNames.size())
    return PhysicalSpell::None;
  auto tag = spellFxInstanceNames.at(uint16_t(splId));
  for(auto& c:tag)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  if(tag=="WINDFIST" || tag=="STORMFIST")
    return PhysicalSpell::WindFist;
  if(tag=="WHIRLWIND")
    return PhysicalSpell::Whirlwind;
  if(tag=="INSTANTFIREBALL" || tag=="CHARGEFIREBALL" || tag=="FIREBALL")
    return PhysicalSpell::Fireball;
  if(tag=="ICECUBE" || tag=="ICEBLOCK")
    return PhysicalSpell::IceCube;
  return PhysicalSpell::None;
  }

std::string_view GameScript::spellTag(int32_t splId) const {
  if(splId<0 || size_t(splId)>=spellFxInstanceNames.size())
    return {};
  return spellFxInstanceNames.at(uint16_t(splId));
  }

std::vector<GameScript::DlgChoice> GameScript::dialogChoices(std::shared_ptr<NpcRecord> player,
                                                             std::shared_ptr<NpcRecord> hnpc,
                                                             const std::vector<uint32_t>& except,
                                                             bool includeImp) {
  ScopeVar self (storyActorSlot("SELF"),hnpc);
  ScopeVar other(storyActorSlot("OTHER"),player);
  std::vector<daedalus::IInfo*> hDialog;
  for(auto& info : dialogsInfo) {
    if(info->npc==static_cast<int>(static_cast<const daedalus::INpc&>(*hnpc).symbol_index())) {
      hDialog.push_back(info.get());
      }
    }

  std::vector<DlgChoice> choice;
  for(int important=includeImp ? 1 : 0;important>=0;--important){
    for(auto& i:hDialog) {
      const daedalus::IInfo& info = *i;
      if(disabledDialogInfoIds.contains(info.symbol_index()))
        continue;
      if(info.important!=important)
        continue;
      const auto* bennet = bennetOreDialog(info);
      bool npcKnowsInfo = false;
      if(bennet) {
        BennetLookupAudit audit(bennetLookupScope);
        npcKnowsInfo = dlgKnownInfos.contains({static_cast<const daedalus::INpc&>(*player).symbol_index(),bennet->infoId});
        } else {
        npcKnowsInfo = doesNpcKnowInfo(*player,info.symbol_index());
        }
      if(npcKnowsInfo && !info.permanent)
        continue;

      if(info.important && info.permanent){
        bool skip=false;
        for(auto i:except)
          if(static_cast<int>(i)==info.information){
            skip=true;
            break;
            }
        if(skip)
          continue;
        }

      bool valid=true;
      if(bennet) {
        auto& overlay = Gothic::inst().dialogScriptFn;
        int32_t result = 0;
        if(overlay && overlay(bennet->conditionId,result)) {
          valid = result!=0;
          } else {
          BennetLookupAudit audit(bennetLookupScope);
          auto* hero = findNpc(player.get());
          auto* npc = findNpc(hnpc.get());
          valid = hero!=nullptr && npc!=nullptr && bennetOffer(*bennet,*hero,*npc);
          }
        } else if(info.condition) {
        valid = dialogFunction(uint32_t(info.condition))!=0;
        }
      if(GameHost::inst().dialogFilterFn) {
        const DialogNodeRef ref{
          info.symbol_index(),
          info.condition > 0 ? uint32_t(info.condition) : 0u,
          info.information > 0 ? uint32_t(info.information) : 0u,
          info.npc > 0 ? uint32_t(info.npc) : 0u,
          };
        GameHost::inst().dialogFilterFn(ref, valid);
        }
      if(valid) {
        if(auto* mh = world().modHost(); mh != nullptr && mh->hasMods()) {
          if(Npc* npcObj = findNpc(hnpc.get())) {
            const auto symName = storyDialogName(info.symbol_index());
            std::string canonicalId = "base_gothic:";
            canonicalId.reserve(canonicalId.size() + symName.size());
            for(char c : symName)
              canonicalId.push_back(GothicText::asciiLower(c));
            const std::string_view npcSym = world().npcSymbolName(npcObj);
            if(const auto* dlg = owner.contentRegistry().findDialog(canonicalId)) {
              if(dlg->disabled) {
                valid = false;
                } else {
                const auto stockKnown = [this](std::string_view reqDlg) { return hasKnownDialog(reqDlg); };
                if(!modkit::RpgStoryRuntime::checkDeclarativePrerequisites(
                      *dlg, mh->stateStore(), npcSym, storyChapterValue(), stockKnown))
                  valid = false;
                }
              }
            if(valid && mh->hasDialogCanShowHook()) {
              modkit::RealWorldAdapter adapter(world());
              adapter.setSymbolBridge(&symbolBridge);
              modkit::DialogCanShowHookInput in;
              in.player    = adapter.heroId();
              in.npc       = npcObj->entityId();
              in.npcSymbol = std::string(npcSym);
              in.important = (important != 0);
              in.dialogId  = std::move(canonicalId);
              const auto hr = mh->evaluateDialogCanShow(adapter, in);
              if(hr.decided && !hr.visible)
                valid = false;
              }
            }
          }
        }
      if(!valid)
        continue;

      DlgChoice ch;
      ch.title      = info.description;
      ch.scriptFn   = uint32_t(info.information);
      ch.infoSymbol = info.symbol_index();
      ch.infoFn     = uint32_t(info.information);
      ch.handle     = i;
      ch.isTrade    = info.trade!=0;
      ch.sort       = info.nr;
      choice.emplace_back(std::move(ch));
      }
    if(GameHost::inst().dialogExtraFn)
      GameHost::inst().dialogExtraFn(static_cast<const daedalus::INpc&>(*hnpc).symbol_index(),important!=0,choice);
    if(auto* mh = world().modHost(); mh != nullptr && mh->hasMods()) {
      if(Npc* npcObj = findNpc(hnpc.get())) {
        modkit::RealWorldAdapter adapter(world());
        adapter.setSymbolBridge(&symbolBridge);
        adapter.setDocumentHandler([this](const modkit::DocumentOpenSpec& spec) { return openModDocument(spec); });
        std::vector<modkit::ModDialogChoice> modChoices;
        mh->collectDialogChoices(adapter, npcObj->entityId(), world().npcSymbolName(npcObj), important!=0, modChoices);
        for(auto& mc : modChoices) {
          DlgChoice ch;
          ch.title    = std::move(mc.title);
          ch.sort     = mc.nr;
          ch.isTrade  = mc.isTrade;
          ch.external = "modkit:" + mc.dialogId;
          choice.emplace_back(std::move(ch));
          }
        }
      }
    if(!choice.empty()){
      sort(choice);
      return choice;
      }
    }
  sort(choice);
  return choice;
  }

std::vector<GameScript::DlgChoice> GameScript::updateDialog(const GameScript::DlgChoice &dlg, Npc& player,Npc& npc) {
  std::vector<GameScript::DlgChoice> ret;
  if(dlg.handle==nullptr) {
    if(dlg.external.rfind("modkit:", 0) == 0) {
      if(auto* mh = world().modHost(); mh != nullptr && mh->hasMods()) {
        modkit::RealWorldAdapter adapter(world());
        adapter.setSymbolBridge(&symbolBridge);
        std::vector<modkit::ModDialogChoice> sub;
        mh->collectDialogSubChoices(adapter, std::string_view(dlg.external).substr(7),
                                    player.entityId(), npc.entityId(), world().npcSymbolName(&npc), sub);
        for(auto& mc : sub) {
          GameScript::DlgChoice ch;
          ch.title    = std::move(mc.title);
          ch.sort     = mc.nr;
          ch.isTrade  = mc.isTrade;
          ch.external = "modkit:" + mc.dialogId + "#" + mc.choiceId;
          ret.emplace_back(std::move(ch));
          }
        }
      }
    // made at runtime (ai_bridge): its choices, if it has any
    if(!dlg.external.empty() && Gothic::inst().dialogExtraChoicesFn)
      Gothic::inst().dialogExtraChoicesFn(dlg,ret);
    sort(ret);
    return ret;
    }
  const daedalus::IInfo&               info = *dlg.handle;

  ScopeVar self (storyActorSlot("SELF"),npc.handlePtr());
  ScopeVar other(storyActorSlot("OTHER"),player.handlePtr());

  for(size_t i=0;i<info.choices.size();++i){
    auto& sub = info.choices[i];
    if(GameHost::inst().dialogChoiceFilterFn) {
      const DialogNodeRef ref{
        info.symbol_index(),
        info.condition > 0 ? uint32_t(info.condition) : 0u,
        info.information > 0 ? uint32_t(info.information) : 0u,
        info.npc > 0 ? uint32_t(info.npc) : 0u,
        };
      if(!GameHost::inst().dialogChoiceFilterFn(ref, sub.function))
        continue;
      }
    GameScript::DlgChoice ch;
    ch.title      = sub.text;
    ch.scriptFn   = uint32_t(sub.function);
    ch.infoSymbol = info.symbol_index();
    ch.infoFn     = uint32_t(info.information);
    ch.handle     = dlg.handle;
    ch.isTrade    = false;
    ch.sort       = int(i);
    ret.push_back(ch);
    }

  if(auto* mh = world().modHost(); mh != nullptr && mh->hasMods()) {
    modkit::RealWorldAdapter adapter(world());
    adapter.setSymbolBridge(&symbolBridge);
    const auto symName = storyDialogName(info.symbol_index());
    std::string canonicalId = "base_gothic:";
    canonicalId.reserve(canonicalId.size() + symName.size());
    for(char c : symName)
      canonicalId.push_back(GothicText::asciiLower(c));
    std::vector<modkit::ModDialogChoice> sub;
    mh->collectDialogSubChoices(adapter, canonicalId, player.entityId(), npc.entityId(),
                                world().npcSymbolName(&npc), sub);
    for(auto& mc : sub) {
      GameScript::DlgChoice ch;
      ch.title    = std::move(mc.title);
      ch.sort     = mc.nr;
      ch.isTrade  = mc.isTrade;
      ch.external = "modkit:" + mc.dialogId + "#" + mc.choiceId;
      ret.emplace_back(std::move(ch));
      }
    }

  sort(ret);
  return ret;
  }

DlgExecResult GameScript::exec(const GameScript::DlgChoice &dlg, Npc& player, Npc& npc) {
  ScopeVar self (storyActorSlot("SELF"),npc.handlePtr());
  ScopeVar other(storyActorSlot("OTHER"),player.handlePtr());
  DlgExecResult execOut;

  auto configureAdapter = [&](modkit::RealWorldAdapter& adapter) {
    adapter.setSymbolBridge(&symbolBridge);
    adapter.setDocumentHandler([this](const modkit::DocumentOpenSpec& spec) { return openModDocument(spec); });
    adapter.setChapterHandler([this](int32_t ch, const modkit::ChapterDef* def) {
      setGlobalIntSymbol("KAPITEL", ch);
      if(def != nullptr)
        Gothic::inst().showChapterBanner(def->title, def->subtitle, def->image, def->sound, def->durationMs);
      else
        Gothic::inst().showChapterBanner("Chapter " + std::to_string(ch), "", "", "", 6000);
      });
    };

  if(dlg.handle==nullptr) {
    if(&player!=&npc)
      player.stopAnim("");
    if(dlg.external.rfind("modkit:", 0) == 0) {
      if(auto* mh = world().modHost()) {
        modkit::RealWorldAdapter adapter(world());
        configureAdapter(adapter);
        const auto hr = mh->execDialogResult(adapter, std::string_view(dlg.external).substr(7),
                                             player.entityId(), npc.entityId(), world().npcSymbolName(&npc));
        execOut.openTrade = hr.openTrade;
        execOut.endDialog = hr.endDialog;
        }
      }
    else if(Gothic::inst().dialogExtraExecFn) {
      Gothic::inst().dialogExtraExecFn(dlg,player,npc);
      }
    Gothic::inst().onDialogChosen(dlg,player,npc);
    return execOut;
    }
  daedalus::IInfo& info = *dlg.handle;

  if(&player!=&npc)
    player.stopAnim("");
  if(auto* mh = world().modHost(); mh != nullptr && mh->hasDialogExecHook()) {
    modkit::RealWorldAdapter adapter(world());
    configureAdapter(adapter);
    modkit::DialogExecHookInput in;
    in.player    = player.entityId();
    in.npc       = npc.entityId();
    in.npcSymbol = std::string(world().npcSymbolName(&npc));
    const auto symName = storyDialogName(info.symbol_index());
    in.dialogId  = "base_gothic:";
    for(char c : symName)
      in.dialogId.push_back(GothicText::asciiLower(c));
    const auto hr = mh->evaluateDialogExec(adapter, in);
    execOut.openTrade |= hr.openTrade;
    execOut.endDialog |= hr.endDialog;
    if(hr.handled) {
      Gothic::inst().onDialogChosen(dlg, player, npc);
      return execOut;
      }
    }
  auto& pl = player.handle();

  auto runPatchedStockActions = [&]() {
    if(info.information != int(dlg.scriptFn))
      return;
    if(auto* mh = world().modHost(); mh != nullptr && mh->hasMods()) {
      const auto symName = storyDialogName(info.symbol_index());
      std::string canonId = "base_gothic:";
      canonId.reserve(canonId.size() + symName.size());
      for(char c : symName)
        canonId.push_back(GothicText::asciiLower(c));
      const auto& reg = owner.contentRegistry();
      if(const auto* dlgDef = reg.findDialog(canonId); dlgDef != nullptr && !dlgDef->actions.empty()) {
        modkit::RealWorldAdapter adapter(world());
        configureAdapter(adapter);
        const auto ar = modkit::RpgStoryRuntime::executeActions(
          dlgDef->actions, &reg, mh->stateStore(), adapter, player.entityId(), npc.entityId(), dlgDef->ownerMod,
          [mh, &adapter](int32_t nextCh) { mh->advanceStoryChapter(adapter, nextCh); },
          [&adapter](std::string_view trigFn) { adapter.fireTrigger(trigFn); },
          [mh, &adapter](const modkit::QuestRuntimeState& q, std::string_view entry) {
            mh->dispatchQuestChanged(adapter, q, entry);
            },
          [mh, &adapter](modkit::EntityId ent, int32_t) { mh->checkLevelUp(adapter, ent); });
        execOut.openTrade |= ar.openTrade;
        execOut.endDialog |= ar.endDialog;
        }
      }
    };

  if(const auto* bennet = bennetOreDialog(info); bennet!=nullptr && dlg.scriptFn==uint32_t(info.information)) {
    if(npc.instanceSymbol()!=size_t(info.npc) || &player==&npc)
      return execOut;
    const std::pair<size_t,size_t> known = {static_cast<const daedalus::INpc&>(pl).symbol_index(),bennet->infoId};
    bool newlyKnown = false;
    {
      BennetLookupAudit audit(bennetLookupScope);
      newlyKnown = dlgKnownInfos.insert(known).second;
      }
    auto& overlay = Gothic::inst().dialogScriptFn;
    int32_t result = 0;
    if(!overlay || !overlay(bennet->answerId,result)) {
      BennetLookupAudit audit(bennetLookupScope);
      if(!bennetExecute(*bennet,player,npc)) {
        if(newlyKnown)
          dlgKnownInfos.erase(known);
        return execOut;
        }
      }
    runPatchedStockActions();
    Gothic::inst().onDialogChosen(dlg,player,npc);
    return execOut;
    }

  if(info.information==int(dlg.scriptFn)) {
    setNpcInfoKnown(pl,info);
    } else {
    for(size_t i=0;i<info.choices.size();){
      if(info.choices[i].function==int(dlg.scriptFn))
        info.choices.erase(info.choices.begin()+int(i)); else
        ++i;
      }
    }
  const auto function = storyProgramName(dlg.scriptFn);
  std::shared_ptr<HeroDeed> pickpocket;
  if(function.ends_with("_DOIT") &&
     (function.find("PICKPOCKET")!=std::string::npos || function=="DIA_CASSIA_PICKME_DOIT")) {
    pickpocket = HeroDeed::capture(player,"pickpocket",&npc);
    if(pickpocket!=nullptr) {
      pickpocket->inventoryBefore = HeroDeed::inventory(player);
      pickpocket->pickedPocketBefore = HeroDeed::aivar(npc,"AIV_PLAYERHASPICKEDMYPOCKET");
      }
    }
  dialogFunction(dlg.scriptFn);
  runPatchedStockActions();
  Gothic::inst().onDialogChosen(dlg,player,npc);
  if(pickpocket!=nullptr) {
    pickpocket->inventoryAfter = HeroDeed::inventory(player);
    pickpocket->pickedPocketAfter = HeroDeed::aivar(npc,"AIV_PLAYERHASPICKEDMYPOCKET");
    pickpocket->caught = HeroDeed::aivar(npc,"AIV_ATTACKREASON")==HeroDeed::constant(npc,"AR_Theft");
    if(pickpocket->caught)
      pickpocket->witnessed(npc);
    Gothic::inst().onHeroDeed(*pickpocket);
    }
  return execOut;
  }

bool GameScript::hasKnownDialog(std::string_view dialogId) const {
  if(dialogId.empty())
    return false;
  std::string_view sym = dialogId;
  if(const size_t colon = sym.find(':'); colon != std::string_view::npos) {
    const std::string_view ns = sym.substr(0, colon);
    if(ns != "base_gothic" && ns != "gothic")
      return false;
    sym = sym.substr(colon + 1);
    }
  if(sym.empty())
    return false;
  std::string upper(sym);
  for(char& c : upper)
    c = GothicText::asciiUpper(c);
  const auto* info = storyDialog(upper);
  if(info == nullptr)
    return false;
  const Npc* hero = world().player();
  if(hero == nullptr || hero->handlePtr() == nullptr)
    return false;
  return doesNpcKnowInfo(*hero->handlePtr(), info->symbol_index());
  }

void GameScript::printCannotUseError(Npc& npc, int32_t atr, int32_t nValue) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroEquipDenial(npc.isPlayer(),atr,nValue);
  }

void GameScript::printCannotCastError(Npc &npc, int32_t plM, int32_t itM) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroCastDenial(npc.isPlayer(),itM,plM);
  }

void GameScript::printCannotBuyError(Npc &npc) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroFeedback("PRINT_TRADE_NOT_ENOUGH_GOLD");
  }

void GameScript::printMobMissingItem(Npc &npc) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroFeedback("PRINT_MISSINGITEM","$MISSINGITEM",true);
  }

void GameScript::printMobMissingKey(Npc& npc) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroFeedback("PRINT_KEYMISSING","$KEYMISSING",true);
  }

void GameScript::printMobAnotherIsUsing(Npc &npc) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroFeedback("PRINT_ANOTHERUSER",{},true);
  }

void GameScript::printMobMissingKeyOrLockpick(Npc& npc) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroFeedback("PRINT_PICKLOCK_OR_KEYMISSING","$PICKLOCKORKEYMISSING",true);
  }

void GameScript::printMobMissingLockpick(Npc& npc) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroMissingLockpick();
  }

void GameScript::printMobTooFar(Npc& npc) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockHeroFeedback("PRINT_TOOFAR_AWAY",{},true);
  }

void GameScript::invokeState(const std::shared_ptr<NpcRecord>& actor, const std::shared_ptr<NpcRecord>& other,
                             const char* name) {
  if(const auto id = storyScriptFunctionId(name))
    invokeState(findNpc(actor.get()),findNpc(other.get()),nullptr,ScriptFn(*id));
  }

int GameScript::invokeState(Npc* npc, Npc* other, Npc* victim, ScriptFn fn) {
  if(!fn.isValid())
    return 0;
  if(fn==ZS_Talk && (other==nullptr || !other->isPlayer())) {
    Log::e("Unexpected talk perception actor");
    return 0;
    }

  const auto id = uint32_t(fn.ptr);
  if(npc!=nullptr && modRoutineRuntime.hasRoutine(fn)) {
    modRoutineRuntime.applyRoutineToNpc(world(),*npc,fn);
    return 0;
    }
  if(npc!=nullptr && modRoutineRuntime.hasPhase(fn)) {
    modkit::RpgRoutineRuntime::RunCallbacks cb;
    cb.perceptionHelper = [this,npc](std::string_view preset) {
      std::string upper;
      upper.reserve(preset.size());
      for(char ch : preset)
        upper.push_back(GothicText::asciiUpper(ch));
      const auto self = std::static_pointer_cast<daedalus::INpc>(npc->handlePtr());
      clearPerceptions(self);
      if(upper == "PERCEPTION_SET_MONSTER_RTN")
        enableMonsterRoutinePerceptions(*npc);
      else if(upper == "PERCEPTION_SET_MINIMAL")
        setPerceptionPreset(false,self);
      else
        setPerceptionPreset(true,self);
      };
    cb.createItem = [this,npc](int32_t item) {
      if(item>0)
        storeItem(npc->addItem(uint32_t(item),1));
      };
    cb.onEnter = routineEnterFn;
    cb.onExit  = routineExitFn;
    return modRoutineRuntime.runPhase(world(),*npc,fn,cb);
    }
  if(const auto prepared = routineDefinitions.routines.find(id); prepared!=routineDefinitions.routines.end()) {
    NpcActivityProbe::Phase phase(npc,prepared->second.name);
    phase.fromRecord();
    addPreparedRoutine(npc,prepared->second);
    return 0;
    }
  ScopeCtx ctx(*this,npc!=nullptr ? npc->processPolicy() : NpcProcessPolicy::AiNormal);
  ScopeVar self(storyActorSlot("SELF"),npc!=nullptr ? npc->handlePtr() : nullptr);
  ScopeVar target(storyActorSlot("OTHER"),other!=nullptr ? other->handlePtr() : nullptr);
  ScopeVar witness(storyActorSlot("VICTIM"),victim!=nullptr ? victim->handlePtr() : nullptr);
  const auto name = storyProgramName(id);
  ScriptFn exitNextFn;
  if(npc!=nullptr && (bool(routineEnterFn) || bool(routineExitFn))) {
    auto lowerCanonical = [](std::string_view upper) {
      std::string s("base_gothic:");
      s.reserve(s.size() + upper.size());
      for(char c : upper)
        s.push_back(char(std::tolower(static_cast<unsigned char>(c))));
      return s;
      };
    const bool isEndName  = name.starts_with("ZS_") && name.ends_with("_END") && name.size() > 4;
    const bool isLoopName = name.starts_with("ZS_") && name.ends_with("_LOOP") && name.size() > 5;
    std::string_view exitStateUpper;
    if(const auto curIni = npc->currentState(); curIni.isValid()) {
      if(const auto stIt = aiStates.find(uint32_t(curIni.ptr));
         stIt != aiStates.end() && stIt->second.funcEnd == id && !stIt->second.mname.empty())
        exitStateUpper = stIt->second.mname;
      }
    if(exitStateUpper.empty() && isEndName)
      exitStateUpper = name.substr(0, name.size() - 4);

    if(!exitStateUpper.empty()) {
      if(bool(routineExitFn)) {
        modkit::RoutineLifecycleHookInput in;
        in.entity    = npc->entityId();
        in.npcSymbol = std::string(world().npcSymbolName(npc));
        in.stateId   = lowerCanonical(exitStateUpper);
        in.waypoint  = npc->handle().wp;
        const auto t = world().time();
        in.hour      = int32_t(t.hour());
        in.minute    = int32_t(t.minute());
        const auto res = routineExitFn(in);
        if(!res.nextState.empty())
          exitNextFn = findFunction(res.nextState);
        }
      } else if(!isLoopName && bool(routineEnterFn) && name.starts_with("ZS_") && aiStates.contains(id)) {
      modkit::RoutineLifecycleHookInput in;
      in.entity    = npc->entityId();
      in.npcSymbol = std::string(world().npcSymbolName(npc));
      in.stateId   = lowerCanonical(name);
      in.waypoint  = npc->handle().wp;
      const auto t = world().time();
      in.hour      = int32_t(t.hour());
      in.minute    = int32_t(t.minute());
      const auto res = routineEnterFn(in);
      if(!res.nextState.empty()) {
        const ScriptFn nextFn = findFunction(res.nextState);
        if(nextFn.isValid() && nextFn != fn) {
          npc->startState(nextFn, npc->handle().wp, npc->aiState.eTime, false);
          return 0;
          }
        }
      if(res.cancel)
        return -1;
      }
    }
  NpcActivityProbe::Phase phase(npc,name);
  if(npc!=nullptr &&
     (invokeActivity(*npc,id,phase) || invokeNativeRoutine(*npc,id,name,phase))) {
    // The routine phase ran in the engine.
    } else if(npc!=nullptr && usesNativeQuietSound(fn)) {
    phase.fromRecord();
    runQuietSoundReaction(*npc);
    } else if(npc!=nullptr &&
              (invokeNativeRoomPerception(name,phase) || invokeNativeMonsterPerception(name,phase) ||
               invokeNativeRoutineReaction(*npc,name,phase) || invokeNativeTalkPerception(name,phase) ||
               invokeNativeStatusPerception(*npc,name,phase) || invokeNativeHumanPerception(fn,phase))) {
    // The perception ran in the engine.
    } else {
    bool failed = false;
    if(!invokeStockProgram(id,phase.result,&failed) || failed)
      throw BaseStore::Error("missing native NPC behavior " + std::to_string(id) + " " + std::string(name));
    phase.fromRecord();
    }
  if(npc!=nullptr && other!=nullptr)
    if(auto* updated = dynamic_cast<NpcInstance*>(storyActorSlot("OTHER").get()); updated!=nullptr && updated!=&other->handle())
      npc->setOther(findNpc(updated));
  if(npc != nullptr && exitNextFn.isValid())
    npc->aiPush(AiQueue::aiStartState(exitNextFn, 0, nullptr, nullptr, npc->handle().wp));
  return phase.result;
  }

void GameScript::invokeItem(Npc *npc, ScriptFn fn) {
  if(fn==size_t(-1) || fn == 0)
    return;
  const auto* catalog=baseNativeCatalog();
  const auto id=uint32_t(fn.ptr);
  const auto* effect=NativeBaseCatalog::findIdentity(catalog->itemCallbacks,id);
  if(effect==nullptr)
    throw std::runtime_error("unknown item callback "+std::to_string(id));
  if(effect->name.starts_with("EQUIP_") || effect->name.starts_with("UNEQUIP_"))
    return;
  if(itemDefinitions.restoreEffects.contains(id) ||
     itemDefinitions.fullRestoreEffects.contains(id) ||
     itemDefinitions.permanentAttributeEffects.contains(id))
    return;
  if(const auto slotItem = std::dynamic_pointer_cast<daedalus::IItem>(storyActorSlot("ITEM"));
     slotItem != nullptr && uint32_t(slotItem->on_state[0]) == id) {
    const uint32_t itemId = uint32_t(slotItem->symbol_index());
    if(patchedItemRuntimeIds.contains(itemId))
      return;
    if(const auto* arch = owner.contentRegistry().findItemByRuntimeId(itemId);
       arch != nullptr && owner.modHost().hasExternalItemUseEffectHook(arch->id))
      return;
    } else {
    for(const auto& [itemId, rec] : itemDefinitions.items) {
      if(uint32_t(rec.on_state[0]) != id)
        continue;
      if(patchedItemRuntimeIds.contains(itemId))
        return;
      if(const auto* arch = owner.contentRegistry().findItemByRuntimeId(itemId);
         arch != nullptr && owner.modHost().hasExternalItemUseEffectHook(arch->id))
        return;
      }
    }
  ItemActorScope self(storyActorSlot("SELF"),npc);
  if(invokeStockItemProgram(id)) {
    handledUseInvoke = {npc, id};
    return;
    }
  if(effect->name=="USE_RAKE")
    return;
  int32_t result=0;
  bool failed=false;
  if(invokeStockProgram(id,result,&failed) && !failed) {
    handledUseInvoke = {npc, id};
    return;
    }
  throw std::runtime_error("missing or failed item effect "+effect->name);
  }

int GameScript::invokeMana(Npc &npc, Npc* target, int mana) {
  return evaluateG2SpellMana(npc, target, mana, false);
  }

int GameScript::invokeManaRelease(Npc &npc, Npc* target, int mana) {
  return evaluateG2SpellMana(npc, target, mana, true);
  }

void GameScript::invokeSpell(Npc &npc, Npc* target, Item &it) {
  executeG2SpellCast(npc, target, it);
  }

int GameScript::invokeCond(Npc& npc, std::string_view name) {
  const auto id = storyScriptFunctionId(name);
  if(!id) {
    Gothic::inst().onPrint("MOBSI::conditionFunc is not invalid");
    return 1;
    }
  ScopeVar self(storyActorSlot("SELF"),npc.handlePtr());
  int32_t result = 0;
  bool failed = false;
  if(!invokeStockProgram(*id,result,&failed) || failed)
    throw BaseStore::Error("missing native interaction condition " + std::string(name));
  return result;
  }

void GameScript::invokePickLock(Npc& npc, int bSuccess, int bBrokenOpen) {
  ItemActorScope self(storyActorSlot("SELF"),&npc);
  runStockPickLock(bSuccess,bBrokenOpen);
  }

void GameScript::invokeRefreshAtInsert(Npc& npc) {
  LoadProbe::Startup::Detail::Scope detail("refresh_at_insert");
  ScopeVar self(storyActorSlot("SELF"),npc.handlePtr());
  refreshNpcAtInsert(npc);
  }

CollideMask GameScript::canNpcCollideWithSpell(Npc& npc, Npc* shooter, int32_t spellId) {
  return checkG2SpellCollide(npc, shooter, spellId);
  }

std::string_view GameScript::spellCastAnim(Npc& npc, Item &it) {
  if(owner.contentRegistry().findSpellByRuntimeId(it.spellId()) != nullptr)
    return modkit::SpellRuntime::spellCastAnim(npc, it, activeSpellRegistry());
  if(spellFxAniLetters.empty())
    return "FIB";
  return spellFxAniLetters.at(uint16_t(it.spellId()));
  }

bool GameScript::aiOutput(Npc &npc, std::string_view outputname, bool overlay) {
  const std::string audioCue = resolveOutputAudioCue(outputname);
  uint64_t   dt = 0;

  std::shared_ptr<LipSync::Track> voice;
  world().addDlgSound(audioCue, npc.mapHeadBone(), WorldSound::talkRange, dt, &voice);
  npc.startSpeech(std::move(voice));
  npc.setAiOutputBarrier(messageTime(outputname),overlay);

  return true;
  }

bool GameScript::aiOutputSvm(Npc &npc, std::string_view outputname, std::string_view svm, Npc* target, bool overlay) {
  if(overlay) {
    if(tickCount()<svmBarrier)
      return true;
    svmBarrier = tickCount()+messageTime(outputname);
    }

  if(!outputname.empty()) {
    if(auto& fn = Gothic::inst().interceptSvm; fn && fn(npc,svm,outputname,target,overlay)) {
      npc.setAiOutputBarrier(messageTime(outputname),overlay);
      return true;
      }
    return aiOutput(npc,outputname,overlay);
    }
  return true;
  }

bool GameScript::isDead(const Npc &pl) {
  return pl.isInState(ZS_Dead);
  }

bool GameScript::isUnconscious(const Npc &pl) {
  return pl.isInState(ZS_Unconscious);
  }

void GameScript::skipImportantInfos(Npc& npc, Npc& pl) {
  for(auto& info:dialogsInfo)
    if(info->npc==int32_t(npc.instanceSymbol()) && info->important && !info->permanent)
      setNpcInfoKnown(pl.handle(),*info);
  }

bool GameScript::isTalk(const Npc &pl) {
  return pl.isInState(ZS_Talk);
  }

bool GameScript::isAttack(const Npc& pl) const {
  return pl.isInState(ZS_Attack) || pl.isInState(ZS_MM_Attack);
  }

std::string_view GameScript::messageFromSvm(std::string_view id, int voice) const {
  return svm->find(id,voice);
  }

std::string_view GameScript::originalMessageName(std::string_view id) const {
  const auto* block = OutputUnits::originalBlock(dialogs,dialogNames,id);
  return block ? std::string_view(block->name) : std::string_view{};
  }

std::string_view GameScript::messageByName(std::string_view id) const {
  std::string_view ext;
  uint32_t         extTime = 0;
  if(auto& fn = Gothic::inst().externalMessageFn; fn && fn(id,ext,extTime))
    return ext;

  if(!patchedOuKeys.empty() || !removedOuKeys.empty()) {
    std::string upper;
    upper.reserve(id.size());
    for(char c : id)
      upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
    if(removedOuKeys.contains(upper))
      return "";
    if(const auto it = patchedOuKeys.find(upper); it != patchedOuKeys.end()) {
      if(const auto* entry = owner.contentRegistry().findString(it->second))
        return entry->disabled ? "" : resolvePatchedStringText(*entry);
      }
    }

  const auto* blk = OutputUnits::originalBlock(dialogs,dialogNames,id);
  if(blk == nullptr)
    return "";
  auto msg = OutputUnits::message(*blk);
  if(msg == nullptr)
    return "";
  return msg->text;
  }

uint32_t GameScript::messageTime(std::string_view id) const {
  std::string_view ext;
  uint32_t         extTime = 0;
  if(auto& fn = Gothic::inst().externalMessageFn; fn && fn(id,ext,extTime))
    return extTime;

  if(hasPatchedOutputUnit(id)) {
    const std::string patchedCue = resolveOutputAudioCue(id);
    if(patchedCue.empty())
      return 0;
    }

  static std::string tmp;
  tmp.assign(id);

  uint32_t& time = msgTimings[tmp];
  if(time>0)
    return time;

  const std::string audioCue = resolveOutputAudioCue(id);
  if(audioCue.empty()) {
    time = 0;
    return 0;
    }
  auto s = Resources::loadSoundBuffer(audioCue);
  if(s.timeLength()>0) {
    time = uint32_t(s.timeLength());
    } else {
    auto txt = messageByName(id);
    time = uint32_t(float(GothicText::count(txt))*viewTimePerChar);
    time = std::min(time, 16000u);
    }
  return time;
  }

void GameScript::printNothingToGet() {
  ItemActorScope self(storyActorSlot("SELF"),owner.player());
  runStockHeroEmptyLoot();
  }

void GameScript::useInteractive(const std::shared_ptr<NpcRecord>& actor, std::string_view name) {
  const auto id = storyScriptFunctionId(name);
  if(!id)
    return;
  ScopeVar self(storyActorSlot("SELF"),actor);
  if(!invokeNativeMobState(*id,storyProgramName(*id)))
    Log::e("Unable to run native interaction ",name);
  }

Attitude GameScript::guildAttitude(const Npc &p0, const Npc &p1) const {
  // The approach stand's single target must wander without becoming a combat
  // encounter. Preserve its real guild, including all locomotion parameters.
  if(SimHooks::navDemosNonhostileTarget(p0) || SimHooks::navDemosNonhostileTarget(p1))
    return ATT_NEUTRAL;
  if(!rpgGuildTable.isStandaloneDefaults())
    return rpgGuildTable.guildAttitude(p0, p1);
  auto selfG = std::min<size_t>(gilCount-1,p0.guild());
  auto npcG  = std::min<size_t>(gilCount-1,p1.guild());
  auto ret   = gilAttitudes[selfG*gilCount+npcG];
  return Attitude(ret);
  }

Attitude GameScript::personAttitude(const Npc &p0, const Npc &p1) const {
  if(SimHooks::navDemosNonhostileTarget(p0) || SimHooks::navDemosNonhostileTarget(p1))
    return ATT_NEUTRAL;
  if(!rpgGuildTable.isStandaloneDefaults())
    return rpgGuildTable.personAttitude(p0, p1);
  if(!p0.isPlayer() && !p1.isPlayer())
    return guildAttitude(p0,p1);

  Attitude att=ATT_NULL;
  const Npc& npc = p0.isPlayer() ? p1 : p0;
  att = npc.attitude();
  if(att!=ATT_NULL)
    return att;
  att = guildAttitude(p0,p1);
  return att;
  }

bool GameScript::isFriendlyFire(const Npc& src, const Npc& dst) const {
  if(!rpgGuildTable.isStandaloneDefaults())
    return rpgGuildTable.isFriendlyFire(src, dst, 15);
  const int AIV_PARTYMEMBER = 15;
  if(src.isPlayer())
    return false;
  if(personAttitude(src, dst)==ATT_FRIENDLY)
    return true;
  if(src.handlePtr()->aivar[AIV_PARTYMEMBER]!=0 && dst.isPlayer())
    return true;
  return false;
  }

static bool searchSchemeInList(std::string_view sc, std::string_view list) {
  for(size_t i=0; i<=list.size(); ++i) {
    if(i==list.size() || list[i]==',') {
      if(sc==list.substr(0,i))
        return true;
      if(i==list.size())
        break;
      list = list.substr(i+1);
      i    = 0;
      }
    }
  return false;
  }

BodyState GameScript::schemeToBodystate(std::string_view sc) {
  if(searchSchemeInList(sc,mobSitSchemes))
    return BS_SIT;
  if(searchSchemeInList(sc,mobLieSchemes))
    return BS_LIE;
  if(searchSchemeInList(sc,mobClimbSchemes))
    return BS_CLIMB;
  if(searchSchemeInList(sc,mobNotInterruptableSchemes))
    return BS_MOBINTERACT;
  if(!owner.contentRegistry().schemeBodystates().empty()) {
    const auto bs = modRoutineRuntime.schemeToBodystate(sc);
    if(bs != BS_MOBINTERACT_INTERRUPT)
      return bs;
    }
  return BS_MOBINTERACT_INTERRUPT;
  }

void GameScript::onWldItemRemoved(const Item& itm) {
  onWldInstanceRemoved(&static_cast<const daedalus::IItem&>(itm.handle()));
  }

void GameScript::onWldInstanceRemoved(const RecordInstance* object) {
  if(auto* alias = ownedInstance(object->symbol_index()); alias!=nullptr && alias->get()==object)
    alias->reset();
  }

void GameScript::makeCurrent(Item* item) {
  if(item==nullptr)
    return;
  if(auto* alias = ownedInstance(uint32_t(item->clsId())))
    *alias = std::static_pointer_cast<ItemInstance>(item->handlePtr());
  }

bool GameScript::searchScheme(std::string_view sc, std::string_view listName) {
  std::string_view list = stringSymbol(listName);
  for(size_t i=0; i<=list.size(); ++i) {
    if(i==list.size() || list[i]==',') {
      if(sc==list.substr(0,i))
        return true;
      if(i==list.size())
         break;
      list = list.substr(i+1);
      i    = 0;
      }
    }
  return false;
  }

bool GameScript::hasSymbolName(std::string_view name) {
  return storySymbolIndex(name).has_value();
  }

uint64_t GameScript::tickCount() const {
  return owner.tickCount();
  }

void GameScript::tick(uint64_t) {
  }

void GameScript::isolateRandom(const Npc& actor, uint32_t seed, uint32_t stream) {
  std::seed_seq sequence{seed, stream, 0x5C21D7u};
  isolatedRandom[&actor].seed(sequence);
  }

std::string GameScript::randomState(const Npc* actor) const {
  std::ostringstream out;
  auto it = actor==nullptr ? isolatedRandom.end() : isolatedRandom.find(actor);
  if(it!=isolatedRandom.end())
    out << it->second; else
    out << randGen;
  return out.str();
  }

Npc* GameScript::findNpc(daedalus::INpc *handle) {
  if(handle==nullptr)
    return nullptr;
  assert(handle->user_ptr); // engine bug, if null
  return reinterpret_cast<Npc*>(handle->user_ptr);
  }

Npc* GameScript::findNpc(const std::shared_ptr<daedalus::INpc>& handle) {
  if(handle==nullptr)
    return nullptr;
  assert(handle->user_ptr); // engine bug, if null
  return reinterpret_cast<Npc*>(handle->user_ptr);
  }

Npc* GameScript::findNpcById(const std::shared_ptr<daedalus::DaedalusInstance>& handle) {
  if(handle==nullptr)
    return nullptr;
  if(auto npc = dynamic_cast<const daedalus::INpc*>(handle.get())) {
    assert(npc->user_ptr); // engine bug, if null
    return reinterpret_cast<Npc*>(npc->user_ptr);
    }
  return findNpcById(handle->symbol_index());
  }

Item *GameScript::findItem(daedalus::IItem* handle) {
  if(handle==nullptr)
    return nullptr;
  auto& itData = *handle;
  assert(itData.user_ptr); // engine bug, if null
  return reinterpret_cast<Item*>(itData.user_ptr);
  }

Item* GameScript::findItemById(size_t id) {
  if(id>UINT32_MAX)
    return nullptr;
  const auto* alias = ownedInstance(uint32_t(id));
  return alias==nullptr ? nullptr : findItem(dynamic_cast<ItemInstance*>(alias->get()));
  }

Item* GameScript::findItemById(const std::shared_ptr<daedalus::DaedalusInstance>& handle) {
  if(handle==nullptr)
    return nullptr;
  if(auto itm = dynamic_cast<const daedalus::IItem*>(handle.get())) {
    assert(itm->user_ptr); // engine bug, if null
    return reinterpret_cast<Item*>(itm->user_ptr);
    }
  return findItemById(handle->symbol_index());
  }

Npc* GameScript::findNpcById(size_t id) {
  if(id>UINT32_MAX)
    return nullptr;
  if(id>=modkit::ContentRegistry::ModNpcIdBase) {
    const auto* arch = owner.contentRegistry().findNpcByRuntimeId(uint32_t(id));
    return (arch != nullptr && !arch->disabled) ? world().findNpcByInstance(id) : nullptr;
    }
  auto* alias = ownedInstance(uint32_t(id));
  if(alias==nullptr)
    return nullptr;
  if(auto* actor = dynamic_cast<NpcInstance*>(alias->get()); actor!=nullptr && actor->user_ptr!=nullptr)
    return findNpc(actor);
  if(!npcTemplateId(uint32_t(id)))
    return nullptr;
  auto* actor = world().findNpcByInstance(id);
  *alias = actor!=nullptr ? std::static_pointer_cast<NpcInstance>(actor->handlePtr()) : nullptr;
  return actor;
  }

DialogInstance* GameScript::findInfo(size_t id) {
  if(id>UINT32_MAX)
    return nullptr;
  const auto* slot = ownedInstance(uint32_t(id));
  return slot!=nullptr ? dynamic_cast<DialogInstance*>(slot->get()) : nullptr;
  }

void GameScript::removeItem(Item &it) {
  world().removeItem(it);
  }

void GameScript::setInstanceNPC(std::string_view name, Npc& npc) {
  storyActorSlot(name) = std::static_pointer_cast<NpcInstance>(npc.handlePtr());
  }

void GameScript::setInstanceItem(Npc &holder, size_t itemId) {
  storeItem(holder.getItem(itemId));
  }

AiOuputPipe *GameScript::openAiOuput() {
  return aiDefaultPipe.get();
  }

AiOuputPipe *GameScript::openDlgOuput(Npc &player, Npc &npc) {
  if(player.isPlayer())
    return owner.openDlgOuput(player,npc);
  return owner.openDlgOuput(npc,player);
  }

ScriptFn GameScript::playerPercAssessMagic() {
  const auto id = globalIntSymbol("PLAYER_PERC_ASSESSMAGIC");
  return id ? ScriptFn(uint32_t(*id)) : ScriptFn();
  }

int GameScript::npcDamDiveTime() {
  return globalIntSymbol("NPC_DAM_DIVE_TIME").value_or(0);
  }

uint32_t GameScript::lockPickId() const {
  return lockPickInstance;
  }

std::string_view GameScript::menuMain() const {
  return ::menuMain;
  }

void GameScript::exitsession() {
  if(auto& take = Gothic::inst().takeGameEnd; take && take("finale"))
    return;
  owner.exitSession();
  }

void GameScript::sort(std::vector<GameScript::DlgChoice> &dlg) {
  std::sort(dlg.begin(),dlg.end(),[](const GameScript::DlgChoice& l,const GameScript::DlgChoice& r){
    return std::tie(l.sort,l.scriptFn)<std::tie(r.sort,r.scriptFn); // small hack with scriptfn to reproduce behavior of original game
    });
  }
