#pragma once

#include "aibridge.h"

#include <Tempest/Timer>

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "beasts.h"
#include "bodybridge.h"
#include "bridge_host.h"
#include "deathscan.h"
#include "dialoggraph.h"
#include "fateend.h"
#include "game/bodycontroller.h"
#include "game/gamehost.h"
#include "game/storyscripthost.h"
#include "gameservices.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "necromancy.h"
#include "npccontroller.h"
#include "npcfind.h"
#include "npcobserver.h"
#include "npcview.h"
#include "sessionbranch.h"
#include "speechdirector.h"
#include "storyruntime.h"
#include "storytriggers.h"
#include "storyworld.h"
#include "world/objects/npc.h"
#include "world/world.h"

// last: on Windows these pull in <windows.h>, whose macros (ERROR, VOID, CONST, near, far)
// would rewrite the ZenKit and game declarations above and the names below
#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>
#ifdef _WIN32
#undef ERROR
#undef VOID
#undef CONST
#undef near
#undef far
#endif

namespace bridge_detail {

inline std::string npcSymbol(World& world, const Npc& npc) {
  return AiNpc::npcSymbol(world, npc);
  }

inline Npc* npcBySymbol(World& world, std::string_view symbol) {
  return AiNpc::npcBySymbol(world, symbol);
  }

} // namespace bridge_detail

using bridge_detail::npcSymbol;
using bridge_detail::npcBySymbol;

struct AiBridge::Impl final {
  struct Inbound final {
    enum Kind : uint8_t { Open, Close, Error, Message };
    Kind        kind = Message;
    std::string text;
    };

  Impl();
  ~Impl();

  void bindHost();
  void unbindHost();

  void onTick(uint64_t dt);
  void processInbound(World* world, Inbound& in);
  void onStartLoading();
  void onSessionUnload() {
    speech.onSessionUnload();
    if(auto* world = GameHost::inst().activeWorld()) {
      if(!session.isSaving())
        if(auto* pl = world->player())
          pl->setPlayerPose(false,"world reset");
      observer.cancelDeeds(*world);
      }
    observer.clear();
    view.clear();
    deathScan.clear();
    body.resetObservations();
    }
  void onWorldLoaded();
  void skipIntro(World& world);
  void refreshChronicle();
  void onDebug(const rapidjson::Value& msg);
  void runDebug();
  void runWorldDebug(const rapidjson::Value& msg);
  void onPerception(Npc& self, Npc& other, Npc* victim, PercType perc);
  void onObservedPerception(Npc& self, Npc& other, Npc* victim, PercType perc);
  void onPhysicsNoiseHeard(Npc& self, const PhysicsNoise& noise);
  void onHeroDeed(const HeroDeed& deed);
  void onCombatHit(Npc& npc, Npc& by, int32_t damage, std::string_view kind);
  void onNpcDied(Npc& dead, Npc* killer);
  void onModFact(const modkit::ModFact& fact);
  void onModCatalogChanged();
  void sendModCatalog(World* world);
  bool onSvmLine(Npc& npc, std::string_view svm, std::string_view line, Npc* target, bool overlay);
  // who drives the npc instead of its scripts: "attached", "body" or nobody
  std::string_view npcOwner(const Npc& npc, std::string_view symbol) const;
  bool onConsoleCommand(std::string_view cmd, std::string& reply);

  void handle(World* world, const std::string& text);
  struct HandlerEntry final {
    bool needsWorld = true;
    void (*fn)(Impl&, World*, const rapidjson::Value&, std::string_view) = nullptr;
    };
  static const std::unordered_map<std::string_view,HandlerEntry>& messageHandlers();
  void pumpBodyControl();
  // a graph_patch message: the operations in order, the triggers' to the triggers; the ones not applied
  std::vector<std::string> applyPatch(const rapidjson::Value& msg);

  void send(std::string&& text);
  void sendResult(std::string_view req, bool ok, std::string_view err, std::string_view value = {});
  // debug commands about dialogs (-devmode): they run right away, in the game tick
  void onDialogDebug(World* world, const rapidjson::Value& msg);
  void onStoryEval(World& world, const rapidjson::Value& msg);
  // v13: the necromancer's answer (docs/xardas-wrath.md): `npc` kills the hero, raises him, the game ends
  bool onRaiseDead(World& world, const rapidjson::Value& msg, std::string& err);
  void sendWorld(std::string_view type, World* world);

  std::string          url;
  ix::WebSocket        ws;

  std::mutex           sync;
  std::vector<Inbound> inbound;
  bool                 inboundOverflowLogged = false;
  // Main-thread-only queue for non-body messages received while paused (never re-parsed under `sync`).
  std::deque<Inbound>  deferredInbound;
  // Push-fed DeathScan shared by StoryTriggers and StoryWorld (populated via GameHost::onNpcDied).
  DeathScan            deathScan;

  bool                 connected = false;
  uint64_t             chronicleRequests = 0;
  std::unordered_map<std::string,std::function<void(const ChronicleData&)>,
                     AiNpc::StringHash,AiNpc::StringEqual> chronicleCallbacks;
  uint64_t             fateCardRequests = 0;
  std::unordered_map<std::string,std::function<void(const FateCard&)>,
                     AiNpc::StringHash,AiNpc::StringEqual> fateCardCallbacks;
  bool                 replaceSvm = false;
  uint64_t             svmLines = 0;
  std::string          lastError;
  std::string          reportedWorld;

  SessionBranch        session;
  BodyBridge           body;
  SpeechDirector       speech{[this](std::string&& s){ send(std::move(s)); },
                              [this]() { return connected; },
                              [this]() { refreshChronicle(); }};

  NpcController        ctrl{[this](std::string&& s){ send(std::move(s)); }};
  NpcObserver          observer{[this](std::string&& s){ send(std::move(s)); },
                                [this](const Npc& npc, std::string_view symbol){ return npcOwner(npc,symbol); }};
  NpcView              view{[this](std::string&& s){ send(std::move(s)); }};
  // wolves hear the hero's voice (v21, docs/beasts.md)
  BeastWatch           beasts{[this](std::string&& s){ send(std::move(s)); }};

  // debug save/load must not run inside the game tick (it clears the world mid-frame):
  // it waits for the application's event loop
  Tempest::Timer       debugTimer;
  Tempest::Timer       bodyTimer;
  std::string          debugReq, debugCmd, debugSlot;

  Necromancy           necro;
  // v56: the final card at any end of the game (docs/achievements.md)
  FateEnd              fate;
  // what the director's programs and conditions run on, in dialogs and triggers (docs/director.md, stage 3)
  StoryRuntime         runtime{[this](const std::string& npc, const std::string& text) {
                                 return speech.storyLine(npc,text);
                                 }};
  DialogGraph          graph{[this](std::string&& s){ send(std::move(s)); },
                             [this](const std::string& npc, const std::string& text) {
                               return speech.storyLine(npc,text);
                               },
                             runtime};
  // the director's triggers: an event, a condition, a program (v35)
  StoryTriggers        triggers{runtime,[this](std::string&& s){ send(std::move(s)); }};
  // the director's hands in the world: tagged creatures, deaths, effects on npc's (v8)
  StoryWorld           story{[this](std::string&& s){ send(std::move(s)); },
                             [this](World& w, Npc& npc) {
                               BodyController::takeover(npc,"story_takeover");
                               std::string err;
                               const auto  symbol = npcSymbol(w,npc);
                               if(ctrl.isAttached(symbol))
                                 ctrl.detach(w,symbol,"story",err);
                               }};
  };
