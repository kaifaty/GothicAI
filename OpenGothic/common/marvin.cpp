#include "marvin.h"
#include "resources.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <type_traits>

#include "utils/string_frm.h"
#include "utils/utf8.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/objects/item.h"
#include "world/triggers/abstracttrigger.h"
#include "graphics/mesh/footik.h"
#include "graphics/mesh/gaze.h"
#include "graphics/mesh/lipsync.h"
#include "graphics/mesh/lean.h"
#include "graphics/mesh/animblend.h"
#include "graphics/mesh/aim.h"
#include "game/archery.h"
#include "game/archerai.h"
#include "game/definitions/basescripts.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/ownsymbols.h"
#include "modkit/modgamerules.h"
#include "modkit/rpg_story_programs.h"
#include "graphics/mesh/flinch.h"
#include "graphics/mesh/talkgestures.h"
#include "graphics/mesh/eyeblink.h"
#include "camera.h"
#include "gothic.h"
#include "modkit/modhost.h"
#include "modkit/worldadapter.h"
#include "settings.h"

static bool startsWith(std::string_view str, std::string_view needle) {
  return needle.size()<=str.size() && GothicText::commonIdentifierPrefix(str,needle).size()==needle.size();
  }

static bool compareNoCase(std::string_view sa, std::string_view sb) {
  return sa.size()==sb.size() && startsWith(sa,sb);
  }

template<class T>
static bool fromString(std::string_view str, T& t) {
  auto err = std::from_chars(str.data(), str.data()+str.size(),t).ec;
  if(err!=std::errc())
    return false;
  return true;
  }

static bool fromString(std::string_view str, float& t) {
  t = std::stof(std::string(str));
  return true;
  }

bool Marvin::showChunks = false;

Marvin::Marvin() {
  /* Legend:
   %c - NPC or item instance
   %v - game variable
   %s - any string
   %d - integer
   %f - floating point number
   */
  // http://forenarchiv.worldofplayers.de/thread.php?id=85859&post=45890#45890
  cmd = std::vector<Cmd>{
    {"census",                     C_Census},
    {"playvideo %s",               C_PlayVideo},
    {"mod list",                   C_ModList},
    {"mod reload %s",              C_ModReloadArg},
    {"mod reload",                 C_ModReload},
    {"mod disable %s",             C_ModDisable},
    {"mod enable %s",              C_ModEnable},
    {"mod craft %s",               C_ModCraft},
    {"mod panel %s",               C_ModPanel},
    {"mod hub",                    C_ModHub},
    // gdb-like commands
    {"p %v",                       C_PrintVar},
    // similar to "Marvin Helper" https://steamcommunity.com/sharedfiles/filedetails/?id=2847617433
    {"set var %v %s",              C_SetVar},

    // animation
    {"play ani %s",                C_PlayAni},
    {"play faceani %s",            C_Invalid},
    {"remove overlaymds %s",       C_Invalid},
    {"toggle aniinfo",             C_Invalid},
    {"zoverlaymds apply",          C_Invalid},
    {"zoverlaymds remove",         C_Invalid},
    {"zstartani %s %s",            C_Invalid},
    {"ztoggle modelskeleton",      C_Invalid},
    {"ztoggle rootsmoothnode",     C_Invalid},
    {"ztoggle vobmorph",           C_Invalid},

    // rendering
    {"set clipfactor %d",          C_Invalid},
    {"toggle frame",               C_ToggleFrame},
    {"toggle chunks",              C_ToggleChunks},
    {"zfogzone",                   C_Invalid},
    {"zhighqualityrender",         C_Invalid},
    {"zmark",                      C_Invalid},
    {"zprogmeshlod",               C_Invalid},
    {"zrmode flat",                C_Invalid},
    {"zrmode mat",                 C_Invalid},
    {"zrmode wire",                C_Invalid},
    {"zrmode wmat",                C_Invalid},
    {"zset levelclipscaler %f",    C_Invalid},
    {"zset nearclipz %f",          C_Invalid},
    {"zset vobfarclipscaler %f",   C_Invalid},
    {"ztoggle ambientvobs",        C_Invalid},
    {"ztoggle flushambientcol",    C_Invalid},
    {"ztoggle lightstat",          C_Invalid},
    {"ztoggle markpmeshmaterials", C_Invalid},
    {"ztoggle matmorph",           C_Invalid},
    {"ztoggle renderorder",        C_Invalid},
    {"ztoggle renderportals",      C_Invalid},
    {"ztoggle rendervob",          C_Invalid},
    {"ztoggle showportals",        C_Invalid},
    {"ztoggle showtraceray",       C_ToggleShowRay},
    {"ztoggle tnl",                C_Invalid},
    {"ztoggle vobbox",             C_ToggleVobBox},
    {"toggle melee_blade_draw",    C_ToggleMeleeBladeDraw},
    {"toggle melee_blade_labels",  C_ToggleMeleeBladeLabels},
    {"zvideores %d %d %d",         C_Invalid},

    // game
    {"LC1",                        C_Invalid},
    {"LC2",                        C_Invalid},
    {"load game",                  C_Invalid},
    {"save game",                  C_Invalid},
    {"save zen",                   C_Invalid},
    {"set time %d %d",             C_SetTime},
    {"spawnmass %d",               C_Invalid},
    {"spawnmass giga %d",          C_Invalid},
    {"toggle desktop",             C_ToggleDesktop},
    {"toggle freepoints",          C_Invalid},
    {"toggle screen",              C_Invalid},
    {"toggle time",                C_ToggleTime},
    {"toggle wayboxes",            C_Invalid},
    {"toggle waynet",              C_Invalid},
    {"version",                    C_Invalid},
    {"zstartrain",                 C_StartRain},
    {"zstoprain",                  C_StopRain},
    {"zstartsnow",                 C_Invalid},
    {"ztimer multiplyer %f",       C_TimeMultiplyer},
    {"ztimer realtime",            C_TimeRealtime},
    {"ztoggle helpervisuals",      C_Invalid},
    {"ztoggle showzones",          C_Invalid},
    {"ztrigger %s",                C_ZTrigger},
    {"zuntrigger %s",              C_ZUntrigger},

    {"cheat full",                 C_CheatFull},
    {"cheat god",                  C_CheatGod},
    {"kill",                       C_Kill},

    {"aigoto %s",                  C_AiGoTo},
    {"goto waypoint %s",           C_GoToWayPoint},
    {"goto pos %f %f %f",          C_GoToPos},
    {"goto vob %c %d",             C_GoToVob},
    {"goto camera",                C_GoToCamera},

    {"camera autoswitch",          C_CamAutoswitch},
    {"camera mode",                C_CamMode},
    {"toggle camdebug",            C_ToggleCamDebug},
    {"toggle camera",              C_ToggleCamera},
    {"toggle inertiatarget",       C_ToggleInertia},
    {"ztoggle timedemo",           C_ZToggleTimeDemo},
    {"insert %c",                  C_Insert},

    {"toggle gi",                  C_ToggleGI},
    {"toggle vsm",                 C_ToggleVsm},
    {"toggle pathtrace",           C_TogglePathtrace},
    {"toggle footik",              C_ToggleFootIk},
    {"toggle gaze",                C_ToggleGaze},
    {"toggle lipsync",             C_ToggleLipSync},
    {"toggle lean",                C_ToggleLean},
    {"toggle aniblend",            C_ToggleAniBlend},
    {"toggle aim",                 C_ToggleAim},
    {"toggle gestures",            C_ToggleGestures},
    {"toggle blink",               C_ToggleBlink},
    {"toggle bowstrength",         C_ToggleBowStrength},
    {"toggle npcmanualaim",        C_ToggleNpcManualAim},
    {"toggle flinch",              C_ToggleFlinch},
    {"toggle ragdoll",             C_ToggleRagdoll},
    {"toggle ragdoll_quest_guard", C_ToggleRagdollQuestGuard},
    {"toggle living_bodies",      C_ToggleLivingBodies},
    {"toggle arrow_physics",      C_ToggleArrowPhysics},
    {"toggle arrow_sticking",     C_ToggleArrowSticking},
    {"toggle spell_physics",      C_ToggleSpellPhysics},
    {"toggle body_impact_damage", C_ToggleBodyImpactDamage},
    {"toggle body_traces",        C_ToggleBodyTraces},
    {"toggle blood",              C_ToggleBlood},
    // blood <waypoint> [pool|splash] [radius_cm]: a stain on the ground at the point (empty: splash, default size)
    {"blood %s %s %d",            C_Blood},
    {"toggle movable_vobs",       C_ToggleMovableVobs},
    {"toggle item_hulls",         C_ToggleItemHulls},
    {"toggle item_deepest_contact",C_ToggleItemDeepestContact},
    {"toggle ragdoll_birth_guard",C_ToggleRagdollBirthGuard},
    {"toggle ragdoll_brace",      C_ToggleRagdollBrace},
    {"toggle bump_reactions",     C_ToggleBumpReactions},
    {"toggle wall_reach",         C_ToggleWallReach},
    {"toggle wall_stop",          C_ToggleWallStop},
    {"toggle high_fall_ragdoll",  C_ToggleHighFallRagdoll},
    {"toggle traversal",          C_ToggleTraversal},
    {"toggle parkour_skillpacks", C_ToggleParkourSkillpacks},
    {"toggle motion_matching",    C_ToggleMotionMatching},
    {"toggle furniture_parts",    C_ToggleFurnitureParts},
    {"toggle physics_noise",      C_TogglePhysicsNoise},
    {"toggle destruction",        C_ToggleDestruction},
    {"toggle buoyancy",           C_ToggleBuoyancy},
    {"toggle cloth",              C_ToggleCloth},
    {"toggle item_wake",          C_ToggleItemWake},
    {"toggle placed_items",       C_TogglePlacedItems},
    {"toggle character_virtual",  C_ToggleCharacterVirtual},
    {"toggle npc_character_virtual",C_ToggleNpcCharacterVirtual},
    {"toggle monster_character_virtual",C_ToggleMonsterCharacterVirtual},
    {"toggle melee_blade_shadow", C_ToggleMeleeBladeShadow},
    {"toggle melee_physics_hits", C_ToggleMeleePhysicsHits},
    {"toggle melee_reactions",    C_ToggleMeleeReactions},
    {"toggle melee_posture",      C_ToggleMeleePosture},
    {"toggle melee_stagger",      C_ToggleMeleeStagger},
    {"toggle melee_beast_poise",  C_ToggleMeleeBeastPoise},
    {"toggle melee_backstab",     C_ToggleMeleeBackstab},
    {"toggle melee_dodge",        C_ToggleMeleeDodge},
    {"toggle melee_charge",       C_ToggleMeleeCharge},
    {"toggle melee_heal_interrupt", C_ToggleMeleeHealInterrupt},
    {"toggle melee_use_in_hand", C_ToggleMeleeUseInHand},
    {"toggle food_over_time",     C_ToggleFoodOverTime},
    {"toggle melee_ai_dodge",     C_ToggleMeleeAiDodge},
    {"toggle melee_ai_charge",    C_ToggleMeleeAiCharge},
    {"toggle melee_down_tactics", C_ToggleMeleeDownTactics},
    {"toggle melee_hitstop",      C_ToggleMeleeHitStop},
    {"toggle melee_stamina",      C_ToggleMeleeStamina},
    {"toggle melee_parry",        C_ToggleMeleeParry},
    {"toggle melee_parry_ai",     C_ToggleMeleeParryAi},
    };
  }

Marvin::CmdVal Marvin::isMatch(std::string_view inp, const Cmd& cmd) const {
  std::string_view ref  = cmd.cmd;
  CmdVal           ret  = C_Invalid;
  int              argc = 0;

  while(!ref.empty()) {
    size_t wr = ref.find(' ');
    if(wr==std::string_view::npos)
      wr = ref.size();
    size_t wi = inp.find(' ');
    if(wi==std::string_view::npos)
      wi = inp.size();

    auto wref = ref.substr(0,wr);
    auto winp = inp.substr(0,wi);

    bool fullword = true;
    if(wref=="%c")
      wref = completeInstanceName(winp,fullword);
    else if(wref=="%v")
      wref = completeInstanceName(winp,fullword);
    else if(wref=="%s")
      wref = winp;
    else if(wref=="%f" || wref=="%d")
      wref = winp;

    if(!compareNoCase(wref,winp)) {
      if(!startsWith(wref,winp))
        return C_Invalid;
      ret.cmd      = cmd;
      ret.cmd.type = C_Incomplete;
      ret.complete = wref.substr(winp.size());
      ret.fullword = fullword;
      return ret;
      }

    if(ref[0]=='%' && argc<4) {
      ret.argv[argc] = wref;
      ++argc;
      }

    if(ref.size()==wr) {
      if(inp.size()!=winp.size())
        return C_Extra;
      break;
      }

    if(inp.size()==wr)
      return C_Incomplete;

    ref = ref.substr(wr+1);
    inp = inp.substr(std::min(wi+1,inp.size()));
    while(inp.size()>0 && inp[0]==' ')
      inp = inp.substr(1);
    }

  ret.cmd = cmd;
  return ret;
  }

Marvin::CmdVal Marvin::recognize(std::string_view inp) {
  while(inp.size()>0 && inp.back()==' ')
    inp = inp.substr(0,inp.size()-1);
  while(inp.size()>0 && inp[0]==' ')
    inp = inp.substr(1);

  if(inp.size()==0)
    return C_None;

  CmdVal suggestion = C_Invalid;

  for(auto& i:cmd) {
    auto m = isMatch(inp,i);
    if(m.cmd.type==C_Invalid)
      continue;
    if(m.cmd.type!=C_Incomplete)
      return m;
    if(suggestion.cmd.type==C_Incomplete) {
      if(suggestion.cmd.cmd!=m.cmd.cmd && suggestion.complete!=m.complete)
        return C_Incomplete; // multiple distinct commands do match - no suggestion
      suggestion = m;
      continue;
      }
    suggestion = m;
    }

  return suggestion;
  }

bool Marvin::autoComplete(std::string& v) {
  auto ret = recognize(v);
  if(ret.cmd.type==C_Incomplete && !ret.complete.empty()) {
    for(auto& i:ret.complete)
      v.push_back(i);
    if(ret.fullword)
      v.push_back(' ');
    return true;
    }
  return false;
  }

bool Marvin::exec(std::string_view v) {
  if(auto& fn = GameHost::inst().consoleCommandFn) {
    std::string reply;
    if(fn(v,reply)) {
      if(!reply.empty())
        print(reply);
      return true;
      }
    }

  auto ret = recognize(v);
  switch(ret.cmd.type) {
    case C_Census:
      return Resources::writeCensus();
    case C_PlayVideo:
      Gothic::inst().onVideo(ret.argv[0],true);
      return true;
    case C_ModList: {
      World* world = Gothic::inst().world();
      auto* mh = world ? world->modHost() : nullptr;
      if(mh==nullptr || !mh->hasMods()) {
        print("No mods loaded");
        return true;
        }
      for(const auto& s : mh->statuses()) {
        std::string line = s.id + "@" + s.version + (s.enabled ? " [ON]" : " [OFF]") +
                           " schema=" + std::to_string(s.stateSchema) +
                           " faults=" + std::to_string(s.faultCount) +
                           " mem=" + std::to_string(s.liveBytes/1024u) + "KiB";
        if(!s.lastError.empty())
          line += " err=" + s.lastError;
        print(line);
        }
      return true;
      }
    case C_ModReload:
    case C_ModReloadArg: {
      const std::string_view arg = (ret.cmd.type == C_ModReloadArg) ? ret.argv[0] : std::string_view{"--data"};
      if(arg != "--data" && arg != "--full" && arg != "--check") {
        print("Usage: mod reload [--data|--full|--check]");
        return false;
        }
      std::string report;
      bool ok = false;
      if(arg == "--check") {
        ok = GameHost::inst().previewModReload(report);
        for(size_t from = 0; from < report.size();) {
          const size_t to = std::min(report.find('\n', from), report.size());
          print(std::string_view(report).substr(from, to - from));
          from = to + 1;
          }
        return ok;
        }
      if(arg == "--full") {
        ok = GameHost::inst().reloadModFull(report);
        } else {
        GameHost::inst().clearModHud("");
        ok = GameHost::inst().reloadModData(report);
        }
      if(!report.empty())
        print(report);
      return ok;
      }
    case C_ModDisable:
    case C_ModEnable: {
      World* world = Gothic::inst().world();
      auto* mh = world ? world->modHost() : nullptr;
      if(mh==nullptr) {
        print("Mod host unavailable");
        return false;
        }
      const bool en = (ret.cmd.type==C_ModEnable);
      if(!mh->setModEnabled(ret.argv[0], en)) {
        print("Unknown mod: " + std::string(ret.argv[0]));
        return false;
        }
      if(!en)
        Gothic::inst().onClearModHud(ret.argv[0]);
      print(std::string(ret.argv[0]) + (en ? ": enabled" : ": disabled"));
      return true;
      }
    case C_ModCraft: {
      World* world  = Gothic::inst().world();
      Npc*   player = Gothic::inst().player();
      auto*  mh     = world ? world->modHost() : nullptr;
      if(world==nullptr || player==nullptr || mh==nullptr) {
        print("No active world/player/mods");
        return false;
        }
      modkit::RealWorldAdapter adapter(*world);
      const auto res = mh->craftRecipe(adapter, player->entityId(), modkit::EntityId{}, ret.argv[0]);
      if(res.ok) {
        print("Crafted " + std::string(ret.argv[0]));
        return true;
        }
      print("Craft failed: " + res.error);
      return false;
      }
    case C_ModPanel: {
      World* world  = Gothic::inst().world();
      Npc*   player = Gothic::inst().player();
      auto*  mh     = world ? world->modHost() : nullptr;
      if(world==nullptr || player==nullptr || mh==nullptr) {
        print("No active world/player/mods");
        return false;
        }
      modkit::RealWorldAdapter adapter(*world);
      mh->dispatchOpenPanel(adapter, ret.argv[0], player->entityId());
      return true;
      }
    case C_ModHub: {
      World* world = Gothic::inst().world();
      auto* mh = world ? world->modHost() : nullptr;
      if(mh==nullptr || !mh->hasMods()) {
        print("No mods loaded");
        return false;
        }
      modkit::RealWorldAdapter adapter(*world);
      mh->openModHub(adapter);
      return true;
      }
    case C_None:
      return true;
    case C_Incomplete:
    case C_Invalid:
    case C_Extra:
      return false;
    case C_CheatFull:{
      if(auto pl = Gothic::inst().player()) {
        pl->changeAttribute(ATR_HITPOINTS,pl->attribute(ATR_HITPOINTSMAX),false);
        }
      return true;
      }
    case C_StartRain: {
      if(auto w = Gothic::inst().world()) {
        w->setRain(1.f);
        print("rain: on");
        return true;
        }
      return false;
      }
    case C_StopRain: {
      if(auto w = Gothic::inst().world()) {
        w->setRain(0.f);
        print("rain: off");
        return true;
        }
      return false;
      }
    case C_CheatGod: {
      auto& fnt = Resources::font(1.0);
      if(Gothic::inst().isGodMode()) {
        Gothic::inst().setGodMode(false);
        Gothic::inst().onPrintScreen("Godmode off",2,4,1,fnt);
        } else {
        Gothic::inst().setGodMode(true);
        Gothic::inst().onPrintScreen("Godmode on",2,4,1,fnt);
        }
      return true;
      }
    case C_Kill: {
      Npc* player = Gothic::inst().player();
      if(player==nullptr || player->target()==nullptr)
        return false;
      auto target = player->target();
      target->changeAttribute(ATR_HITPOINTS,-target->attribute(ATR_HITPOINTSMAX),false);
      return true;
      }
    case C_AiGoTo: {
      World* world  = Gothic::inst().world();
      Npc*   player = Gothic::inst().player();
      if(world==nullptr || player==nullptr || !player->setInteraction(nullptr))
        return false;
      auto wpoint = world->findPoint(ret.argv[0]);
      if(wpoint==nullptr)
        return false;
      player->aiPush(AiQueue::aiGoToPoint(*wpoint));
      return true;
      }
    case C_GoToPos: {
      Npc* player = Gothic::inst().player();
      if(player==nullptr || !player->setInteraction(nullptr))
        return false;
      int c[3] = {};
      for(int i=0; i<3; ++i) {
        if(!fromString(ret.argv[i], c[i]))
          return false;
        }
      player->setPosition(float(c[0]),float(c[1]),float(c[2]));
      player->updateTransform();
      Gothic::inst().camera()->reset(player);
      return true;
      }
    case C_GoToWayPoint: {
      World* world  = Gothic::inst().world();
      Npc*   player = Gothic::inst().player();
      if(world==nullptr || player==nullptr || !player->setInteraction(nullptr))
        return false;
      auto wpoint = world->findPoint(ret.argv[0]);
      if(wpoint==nullptr)
        return false;
      player->setPosition(wpoint->position());
      player->updateTransform();
      Gothic::inst().camera()->reset(player);
      return true;
      }
    case C_GoToVob: {
      World* world  = Gothic::inst().world();
      Npc*   player = Gothic::inst().player();
      auto   c      = Gothic::inst().camera();
      if(world==nullptr || c==nullptr || player==nullptr)
        return false;
      size_t n = 1;
      if(!ret.argv[1].empty() && !fromString(ret.argv[1], n)) {
        return false;
        }
      return goToVob(*world,*player,*c,ret.argv[0],--n);
      }
    case C_GoToCamera: {
      auto c      = Gothic::inst().camera();
      Npc* player = Gothic::inst().player();
      if(c==nullptr || player==nullptr)
        return false;
      auto pos = c->destTarget();
      player->setPosition(pos.x,pos.y,pos.z);
      player->updateTransform();
      c->reset();
      return true;
      }
    case C_ToggleFrame:{
      Gothic::inst().setFRate(!Gothic::inst().doFrate());
      return true;
      }
    case C_ToggleChunks:{
      showChunks = !showChunks;
      return true;
      }
    case C_ToggleShowRay:{
      Gothic::inst().setVobRays(!Gothic::inst().doVobRays());
      return true;
      }
    case C_ToggleVobBox:{
      Gothic::inst().setVobBox(!Gothic::inst().doVobBox());
      return true;
      }
    case C_ToggleMeleeBladeDraw:{
      Gothic::inst().setMeleeBladeDraw(!Gothic::inst().doMeleeBladeDraw());
      return true;
      }
    case C_ToggleMeleeBladeLabels:{
      Gothic::inst().setMeleeBladeLabels(!Gothic::inst().doMeleeBladeLabels());
      return true;
      }
    case C_ToggleTime:{
      Gothic::inst().setClock(!Gothic::inst().doClock());
      return true;
      }
    case C_TimeMultiplyer: {
      if(auto g = Gothic::inst().gameSession()) {
        float mul = 1;
        if(!fromString(ret.argv[0], mul))
          return false;
        mul = std::max(mul, 0.f);
        g->setTimeMultiplyer(mul);
        return true;
        }
      return false;
      }
    case C_TimeRealtime:{
      if(auto g = Gothic::inst().gameSession()) {
        g->setTimeMultiplyer(1);
        return true;
        }
      return false;
      }
    case C_CamAutoswitch:
      return true;
    case C_CamMode:
      return true;
    case C_ToggleCamDebug:
      if(auto c = Gothic::inst().camera())
        c->toggleDebug();
      return true;
    case C_ToggleCamera: {
      if(auto c = Gothic::inst().camera())
        c->setToggleEnable(!c->isToggleEnabled());
      return true;
      }
    case C_ToggleInertia: {
      if(auto c = Gothic::inst().camera())
        c->setInertiaTargetEnable(!c->isInertiaTargetEnabled());
      return true;
      }
    case C_ZToggleTimeDemo: {
      World* world = Gothic::inst().world();
      if(world==nullptr)
        return false;
      const TriggerEvent evt("TIMEDEMO","",world->tickCount(),TriggerEvent::T_Trigger);
      world->triggerEvent(evt);
      return true;
      }
    case C_ToggleDesktop: {
      Gothic::inst().toggleDesktop();
      return true;
      }
    case C_ZTrigger: {
      World* world = Gothic::inst().world();
      if(world==nullptr)
        return false;
      const TriggerEvent evt(std::string(ret.argv[0]),"",world->tickCount(),TriggerEvent::T_Trigger);
      world->triggerEvent(evt);
      return true;
      }
    case C_ZUntrigger: {
      World* world = Gothic::inst().world();
      if(world==nullptr)
        return false;
      const TriggerEvent evt(std::string(ret.argv[0]),"",world->tickCount(),TriggerEvent::T_Untrigger);
      world->triggerEvent(evt);
      return true;
      }
    case C_Insert: {
      World* world  = Gothic::inst().world();
      Npc*   player = Gothic::inst().player();
      if(world==nullptr || player==nullptr)
        return false;
      return addItemOrNpcBySymbolName(world, ret.argv[0], player->position());
      }
    case C_SetTime: {
      World* world = Gothic::inst().world();
      if(world==nullptr)
        return false;
      return setTime(*world, ret.argv[0], ret.argv[1]);
      }
    case C_PrintVar: {
      World* world  = Gothic::inst().world();
      if(world==nullptr)
        return false;
      return printVariable(world, ret.argv[0]);
      }

    case C_SetVar: {
      World* world  = Gothic::inst().world();
      Npc*   player = Gothic::inst().player();
      if(world==nullptr || player==nullptr)
        return false;
      return setVariable(world, ret.argv[0], ret.argv[1]);
      }

    case C_PlayAni: {
      Npc*   player = Gothic::inst().player();
      if(player==nullptr)
        return false;
      return player->playAnimByName(ret.argv[0], BS_NONE) != nullptr;
      }

    case C_ToggleGI:
      Gothic::inst().toggleGi();
      return true;
    case C_ToggleVsm:
      Gothic::inst().toggleVsm();
      return true;
    case C_TogglePathtrace:
      Gothic::inst().togglePathtrace();
      return true;
    case C_ToggleFootIk:
      FootIk::setEnabled(!FootIk::isEnabled());
      return true;
    case C_ToggleGaze:
      Gaze::setEnabled(!Gaze::isEnabled());
      return true;
    case C_ToggleLipSync:
      LipSync::setEnabled(!LipSync::isEnabled());
      return true;
    case C_ToggleLean:
      Lean::setEnabled(!Lean::isEnabled());
      return true;
    case C_ToggleAniBlend:
      AnimBlend::setEnabled(!AnimBlend::isEnabled());
      return true;
    case C_ToggleAim:
      Aim::setEnabled(!Aim::isEnabled());
      return true;
    case C_ToggleGestures:
      TalkGestures::setEnabled(!TalkGestures::isEnabled());
      return true;
    case C_ToggleBlink:
      EyeBlink::setEnabled(!EyeBlink::isEnabled());
      return true;
    case C_ToggleBowStrength:
      Archery::setBowStrengthEnabled(!Archery::isBowStrengthEnabled());
      return true;
    case C_ToggleNpcManualAim:
      ArcherAi::setEnabled(!ArcherAi::isEnabled());
      return true;
    case C_ToggleFlinch:
      Flinch::setEnabled(!Flinch::isEnabled());
      return true;
    case C_ToggleRagdoll:
      Settings::setI("GAME","ragdoll",Settings::getI("GAME","ragdoll")==0 ? 1 : 0);
      return true;
    case C_ToggleRagdollQuestGuard:
      Settings::setI("GAME","ragdoll_quest_guard",Settings::getI("GAME","ragdoll_quest_guard")==0 ? 1 : 0);
      return true;
    case C_ToggleLivingBodies:
      Settings::setI("GAME","living_bodies",Settings::getI("GAME","living_bodies")==0 ? 1 : 0);
      return true;
    case C_ToggleArrowPhysics:
      Settings::setI("GAME","arrow_physics",Settings::getI("GAME","arrow_physics")==0 ? 1 : 0);
      return true;
    case C_ToggleArrowSticking:
      Settings::setI("GAME","arrow_sticking",Settings::getI("GAME","arrow_sticking")==0 ? 1 : 0);
      return true;
    case C_ToggleSpellPhysics:
      Settings::setI("GAME","spell_physics",Settings::getI("GAME","spell_physics")==0 ? 1 : 0);
      return true;
    case C_ToggleBodyImpactDamage:
      Settings::setI("GAME","body_impact_damage",Settings::getI("GAME","body_impact_damage")==0 ? 1 : 0);
      return true;
    case C_ToggleBodyTraces:
      Settings::setI("GAME","body_traces",Settings::getI("GAME","body_traces")==0 ? 1 : 0);
      return true;
    case C_ToggleBlood: {
      const bool enabled = Settings::getI("GAME","blood")==0;
      Settings::setI("GAME","blood",enabled ? 1 : 0);
      print(enabled ? "Blood: ON" : "Blood: OFF");
      return true;
      }
    case C_Blood: {
      World* world = Gothic::inst().world();
      if(world==nullptr)
        return false;
      const auto* point = world->findPoint(ret.argv[0],false);
      const auto  kind  = ret.argv[1];
      if(point==nullptr || (!kind.empty() && kind!="pool" && kind!="splash")) {
        print("blood <waypoint> [pool|splash] [radius_cm]");
        return false;
        }
      const bool pool   = kind=="pool";
      float      radius = pool ? 40.f : 15.f;
      if(!ret.argv[2].empty()) {
        int value = 0;
        auto err  = std::from_chars(ret.argv[2].data(),ret.argv[2].data()+ret.argv[2].size(),value).ec;
        if(err!=std::errc() || value<=0) {
          print("blood: radius_cm must be a positive number");
          return false;
          }
        radius = float(value);
        }
      const auto id = world->placeBloodStain(point->position(),pool ? BloodStains::Kind::Pool : BloodStains::Kind::Splash,radius);
      if(id!=0)
        print("blood stain "+std::to_string(id)+" at "+point->name); else
        print("blood: none placed (off, or no ground)");
      return id!=0;
      }
    case C_ToggleMovableVobs:
      Settings::setI("GAME","movable_vobs",Settings::getI("GAME","movable_vobs")==0 ? 1 : 0);
      return true;
    case C_ToggleItemHulls:
      Settings::setI("GAME","item_hulls",Settings::getI("GAME","item_hulls")==0 ? 1 : 0);
      return true;
    case C_ToggleItemDeepestContact:
      Settings::setI("GAME","item_deepest_contact",Settings::getI("GAME","item_deepest_contact")==0 ? 1 : 0);
      return true;
    case C_ToggleRagdollBirthGuard:
      Settings::setI("GAME","ragdoll_birth_guard",Settings::getI("GAME","ragdoll_birth_guard")==0 ? 1 : 0);
      return true;
    case C_ToggleRagdollBrace:
      Settings::setI("GAME","ragdoll_brace",Settings::getI("GAME","ragdoll_brace")==0 ? 1 : 0);
      return true;
    case C_ToggleBumpReactions:
      Settings::setI("GAME","bump_reactions",Settings::getI("GAME","bump_reactions")==0 ? 1 : 0);
      return true;
    case C_ToggleWallReach:
      Settings::setI("GAME","wall_reach",Settings::getI("GAME","wall_reach")==0 ? 1 : 0);
      return true;
    case C_ToggleWallStop:
      Settings::setI("GAME","wall_stop",Settings::getI("GAME","wall_stop")==0 ? 1 : 0);
      return true;
    case C_ToggleHighFallRagdoll:
      Settings::setI("GAME","high_fall_ragdoll",Settings::getI("GAME","high_fall_ragdoll")==0 ? 1 : 0);
      return true;
    case C_ToggleTraversal:
      Settings::setI("GAME","traversal",Settings::getI("GAME","traversal")==0 ? 1 : 0);
      return true;
    case C_ToggleParkourSkillpacks:
      Settings::setI("GAME","parkour_skillpacks",Settings::getI("GAME","parkour_skillpacks")==0 ? 1 : 0);
      return true;
    case C_ToggleMotionMatching:
      Settings::setI("GAME","motion_matching",Settings::getI("GAME","motion_matching")==0 ? 1 : 0);
      return true;
    case C_ToggleFurnitureParts:
      Settings::setI("GAME","furniture_parts",Settings::getI("GAME","furniture_parts")==0 ? 1 : 0);
      return true;
    case C_TogglePhysicsNoise:
      Settings::setI("GAME","physics_noise",Settings::getI("GAME","physics_noise")==0 ? 1 : 0);
      return true;
    case C_ToggleDestruction:
      Settings::setI("GAME","destruction",Settings::getI("GAME","destruction")==0 ? 1 : 0);
      return true;
    case C_ToggleBuoyancy:
      Settings::setI("GAME","buoyancy",Settings::getI("GAME","buoyancy")==0 ? 1 : 0);
      return true;
    case C_ToggleCloth: {
      const bool enabled = !Settings::physicsFlags().cloth;
      Settings::setI("GAME","cloth",enabled ? 1 : 0);
      print(enabled ? "Cloth: ON" : "Cloth: OFF");
      return true;
      }
    case C_ToggleItemWake: {
      const bool enabled = !Settings::physicsFlags().itemWake;
      Settings::setI("GAME","item_wake",enabled ? 1 : 0);
      print(enabled ? "Item wake: ON" : "Item wake: OFF");
      return true;
      }
    case C_TogglePlacedItems: {
      const bool enabled = !Settings::physicsFlags().placedItems;
      Settings::setI("GAME","placed_items",enabled ? 1 : 0);
      print(enabled ? "Placed items: ON" : "Placed items: OFF");
      return true;
      }
    case C_ToggleCharacterVirtual: {
      const bool enabled = !Settings::physicsFlags().characterVirtual;
      Settings::setI("GAME","character_virtual",enabled ? 1 : 0);
      print(enabled ? "CharacterVirtual: ON (hero)" : "CharacterVirtual: OFF");
      return true;
      }
    case C_ToggleNpcCharacterVirtual: {
      const bool enabled = !Settings::physicsFlags().npcCharacterVirtual;
      Settings::setI("GAME","npc_character_virtual",enabled ? 1 : 0);
      print(enabled ? "CharacterVirtual: ON (nearby human NPCs)" : "CharacterVirtual: OFF (NPCs)");
      return true;
      }
    case C_ToggleMonsterCharacterVirtual: {
      const bool enabled = !Settings::physicsFlags().monsterCharacterVirtual;
      Settings::setI("GAME","monster_character_virtual",enabled ? 1 : 0);
      print(enabled ? "CharacterVirtual: ON (nearby ground monsters)" : "CharacterVirtual: OFF (monsters)");
      return true;
      }
    case C_ToggleMeleeBladeShadow: {
      const bool enabled = !Settings::physicsFlags().meleeBladeShadow;
      Settings::setI("GAME","melee_blade_shadow",enabled ? 1 : 0);
      print(enabled ? "Melee blade shadow: ON" : "Melee blade shadow: OFF");
      return true;
      }
    case C_ToggleMeleePhysicsHits: {
      const bool enabled = !Settings::physicsFlags().meleePhysicsHits;
      Settings::setI("GAME","melee_physics_hits",enabled ? 1 : 0);
      print(enabled ? "Melee physics hits: ON" : "Melee physics hits: OFF");
      return true;
      }
    case C_ToggleMeleeReactions: {
      const bool enabled = !Settings::physicsFlags().meleeReactions;
      Settings::setI("GAME","melee_reactions",enabled ? 1 : 0);
      print(enabled ? "Melee body reactions: ON" : "Melee body reactions: OFF");
      return true;
      }
    case C_ToggleMeleePosture: {
      const bool enabled = !Settings::physicsFlags().meleePosture;
      Settings::setI("GAME","melee_posture",enabled ? 1 : 0);
      print(enabled ? "Melee posture: ON" : "Melee posture: OFF");
      return true;
      }
    case C_ToggleMeleeStagger: {
      const bool enabled = Settings::getI("GAME","melee_stagger")==0;
      Settings::setI("GAME","melee_stagger",enabled ? 1 : 0);
      print(enabled ? "Melee stagger: ON" : "Melee stagger: OFF");
      return true;
      }
    case C_ToggleMeleeBeastPoise: {
      const bool enabled = Settings::getI("GAME","melee_beast_poise")==0;
      Settings::setI("GAME","melee_beast_poise",enabled ? 1 : 0);
      print(enabled ? "Melee beast poise: ON" : "Melee beast poise: OFF");
      return true;
      }
    case C_ToggleMeleeBackstab: {
      const bool enabled = !Settings::physicsFlags().meleeBackstab;
      Settings::setI("GAME","melee_backstab",enabled ? 1 : 0);
      print(enabled ? "Melee backstab: ON" : "Melee backstab: OFF");
      return true;
      }
    case C_ToggleMeleeDodge: {
      const bool enabled = !Settings::physicsFlags().meleeDodge;
      Settings::setI("GAME","melee_dodge",enabled ? 1 : 0);
      print(enabled ? "Melee dodge: ON" : "Melee dodge: OFF");
      return true;
      }
    case C_ToggleMeleeCharge: {
      const bool enabled = !Settings::physicsFlags().meleeCharge;
      Settings::setI("GAME","melee_charge",enabled ? 1 : 0);
      print(enabled ? "Melee charge: ON" : "Melee charge: OFF");
      return true;
      }
    case C_ToggleMeleeHealInterrupt: {
      const bool enabled = !Settings::physicsFlags().meleeHealInterrupt;
      Settings::setI("GAME","melee_heal_interrupt",enabled ? 1 : 0);
      print(enabled ? "Melee heal interrupt: ON" : "Melee heal interrupt: OFF");
      return true;
      }
    case C_ToggleMeleeUseInHand: {
      const bool enabled = !Settings::physicsFlags().meleeUseInHand;
      Settings::setI("GAME","melee_use_in_hand",enabled ? 1 : 0);
      print(enabled ? "Melee use in hand: ON" : "Melee use in hand: OFF");
      return true;
      }
    case C_ToggleFoodOverTime: {
      const bool enabled = !Settings::physicsFlags().foodOverTime;
      Settings::setI("GAME","food_over_time",enabled ? 1 : 0);
      print(enabled ? "Food over time: ON" : "Food over time: OFF");
      return true;
      }
    case C_ToggleMeleeAiDodge: {
      const bool enabled = !Settings::physicsFlags().meleeAiDodge;
      Settings::setI("GAME","melee_ai_dodge",enabled ? 1 : 0);
      print(enabled ? "Melee AI dodge: ON" : "Melee AI dodge: OFF");
      return true;
      }
    case C_ToggleMeleeAiCharge: {
      const bool enabled = !Settings::physicsFlags().meleeAiCharge;
      Settings::setI("GAME","melee_ai_charge",enabled ? 1 : 0);
      print(enabled ? "Melee AI charge: ON" : "Melee AI charge: OFF");
      return true;
      }
    case C_ToggleMeleeDownTactics: {
      const bool enabled = !Settings::physicsFlags().meleeDownTactics;
      Settings::setI("GAME","melee_down_tactics",enabled ? 1 : 0);
      print(enabled ? "Melee down tactics: ON" : "Melee down tactics: OFF");
      return true;
      }
    case C_ToggleMeleeHitStop: {
      const bool enabled = !Settings::physicsFlags().meleeHitStop;
      Settings::setI("GAME","melee_hitstop",enabled ? 1 : 0);
      print(enabled ? "Melee hit stop: ON" : "Melee hit stop: OFF");
      return true;
      }
    case C_ToggleMeleeStamina: {
      const bool enabled = !Settings::physicsFlags().meleeStamina;
      Settings::setI("GAME","melee_stamina",enabled ? 1 : 0);
      print(enabled ? "Melee stamina: ON" : "Melee stamina: OFF");
      return true;
      }
    case C_ToggleMeleeParry: {
      const bool enabled = !Settings::physicsFlags().meleeParry;
      Settings::setI("GAME","melee_parry",enabled ? 1 : 0);
      print(enabled ? "Melee parry: ON" : "Melee parry: OFF");
      return true;
      }
    case C_ToggleMeleeParryAi: {
      const bool enabled = !Settings::physicsFlags().meleeParryAi;
      Settings::setI("GAME","melee_parry_ai",enabled ? 1 : 0);
      print(enabled ? "Melee parry AI: ON" : "Melee parry AI: OFF");
      return true;
      }
    }

  return true;
  }

bool Marvin::addItemOrNpcBySymbolName(World* world, std::string_view name, const Tempest::Vec3& at) {
  auto& rules = world->rules();
  if(const auto npc = rules.findNpcInstance(name))
    return world->addNpc(*npc,at)!=nullptr;
  if(const auto item = rules.findItemInstance(name))
    return world->addItem(*item,at)!=nullptr;
  return false;
  }

bool Marvin::printVariable(World* world, std::string_view name) {
  auto* mr = dynamic_cast<modkit::ModGameRules*>(&world->rules());
  auto* sp = mr ? mr->storyPrograms() : nullptr;
  if(sp != nullptr && sp->isLoaded()) {
    if(const auto value = sp->globalInt(name)) {
      print(string_frm(name," = ",*value));
      return true;
      }
    if(const auto* slot = sp->runtimeState().find(name)) {
      std::visit([&](const auto& value) {
        if constexpr(std::is_same_v<std::decay_t<decltype(value)>,ScriptVars::Object>)
          print(string_frm(name," = ",value.get()));
        else
          print(string_frm(name," = ",value.values.front()));
        },*slot);
      return true;
      }
    }
  if(const auto* catalog = baseNativeCatalog()) {
    if(const auto* constant = NativeBaseCatalog::findConstant(*catalog,name)) {
      return std::visit([&](const auto& values) {
        if constexpr(std::is_same_v<std::decay_t<decltype(values)>,NativeBaseCatalog::Alias>) {
          return false;
          } else {
          print(string_frm(name," = ",values.front()));
          return true;
          }
        },constant->values);
      }
    }
  return false;
  }

bool Marvin::setVariable(World* world, std::string_view name, std::string_view value) {
  auto* mr = dynamic_cast<modkit::ModGameRules*>(&world->rules());
  auto* sp = mr ? mr->storyPrograms() : nullptr;
  if(sp == nullptr || !sp->isLoaded())
    return false;
  auto* slot = sp->runtimeState().find(name);
  if(slot==nullptr) {
    int32_t number = 0;
    return fromString(value,number) && sp->setGlobalInt(name,number) && printVariable(world,name);
    }
  const bool applied = std::visit([&](auto& current) {
    using Type = std::decay_t<decltype(current)>;
    if constexpr(std::is_same_v<Type,ScriptVars::Object>) {
      print("unable to override instance variable");
      return true;
      } else if constexpr(std::is_same_v<Type,ScriptVars::Array<std::string>>) {
      current.values.front() = value;
      return true;
      } else {
      return fromString(value,current.values.front());
      }
    },*slot);
  return applied && printVariable(world,name);
  }

bool Marvin::setTime(World& world, std::string_view hh, std::string_view mm) {
  int hv = 0, mv = 0;

  auto err = std::from_chars(hh.data(), hh.data()+hh.size(), hv, 10).ec;
  if(err!=std::errc())
    return false;

  err = std::from_chars(mm.data(), mm.data()+mm.size(), mv, 10).ec;
  if(err!=std::errc()) {
    mv = 0;
    }

  if(hv<0 || hv>=24 || mv<0 || mv>=60)
    return false;

  world.setDayTime(hv,mv);
  return true;
  }

bool Marvin::goToVob(World& world, Npc& player, Camera& c, std::string_view name, size_t n) {
  auto& rules = world.rules();
  const auto npcId = rules.findNpcInstance(name);
  const auto itemId = rules.findItemInstance(name);
  const auto* npc = npcId ? world.findNpcByInstance(*npcId,n) : nullptr;
  const auto* item = itemId ? world.findItemByInstance(*itemId,n) : nullptr;
  if(npc==nullptr && item==nullptr)
    return false;

  if(!player.setInteraction(nullptr))
    return false;
  player.setPosition(npc!=nullptr ? npc->position() : item->position());
  player.updateTransform();
  c.reset();
  return true;
  }

std::string_view Marvin::completeInstanceName(std::string_view inp, bool& fullword) const {
  const auto* catalog = baseNativeCatalog();
  auto* world = Gothic::inst().world();
  if(catalog==nullptr || world==nullptr || inp.empty())
    return "";

  std::string_view match;
  const auto consider = [&](std::string_view name) {
    if(!startsWith(name,inp))
      return;

    if(match.empty()) {
      match    = name;
      fullword = true;
      return;
      }
    const auto prefix = GothicText::commonIdentifierPrefix(name,match);
    if(prefix.size()<std::min(name.size(),match.size()))
      fullword = false;
    match = prefix;
    };
  for(const auto& npc:catalog->identities.npcs) consider(npc.name);
  for(const auto& item:catalog->identities.items) consider(item.name);
  for(const auto& state:catalog->states) consider(state.name);
  for(const auto& value:catalog->initialState) consider(value.name);
  for(const auto& constant:catalog->constants) consider(constant.first);
  if(const auto* own = world->rules().ownSymbols())
    for(const auto& entry:own->entries()) consider(entry.name);
  return match;
  }
