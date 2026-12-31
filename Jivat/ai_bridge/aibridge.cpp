#include <Tempest/Application>
#include <Tempest/Log>

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "chronicledata.h"
#include "frameprofile.h"
#include "game/gamerules.h"
#include "game/bodycontroller.h"
#include "game/bodyenginepolicy.h"
#include "game/bodyobservations.h"
#include "game/gamehost.h"
#include "game/storyscripthost.h"
#include "jsonread.h"
#include "jsonwriter.h"
#include "modbridge.h"
#include "npcchests.h"
#include "npcfind.h"
#include "storycast.h"
#include "stucklogger.h"
#include "world/benchhooks.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include "aibridge_impl.h"

using namespace Tempest;

namespace {

constexpr int         ProtocolVersion = 70;
AiBridge*             activeBridge    = nullptr;
constexpr const char* DefaultUrl      = "ws://127.0.0.1:47817";

constexpr size_t      MaxInboundQueue           = 4096;   // cap WS->main-thread queue against stalled/flooded peers
constexpr size_t      MaxTelemetryBufferedBytes = 262144; // drop periodic telemetry when TX buffer exceeds 256 KiB

bool isDroppableTelemetry(std::string_view text) {
  constexpr std::string_view kPrefix = "{\"type\":\"";
  if(!text.starts_with(kPrefix))
    return false;
  const auto rest = text.substr(kPrefix.size());
  return rest.starts_with("npc_roster\"") ||
         rest.starts_with("npc_views\"")  ||
         rest.starts_with("snapshot\"")   ||
         rest.starts_with("beasts\"")     ||
         rest.starts_with("story_world\"");
  }

std::vector<std::string> split(std::string_view s) {
  std::vector<std::string> ret;
  std::istringstream       in{std::string(s)};
  std::string              tok;
  while(in >> tok)
    ret.push_back(tok);
  return ret;
  }

// Returns the substring of `cmd` after the first `skipTokens` whitespace-delimited tokens,
// preserving interior spaces (e.g. file paths in `ai ptt start <path with spaces>`).
std::string_view tailAfterTokens(std::string_view cmd, size_t skipTokens) {
  size_t i = 0;
  const size_t n = cmd.size();
  for(size_t tok = 0; tok < skipTokens; ++tok) {
    while(i < n && std::isspace(static_cast<unsigned char>(cmd[i])))
      ++i;
    while(i < n && !std::isspace(static_cast<unsigned char>(cmd[i])))
      ++i;
    }
  while(i < n && std::isspace(static_cast<unsigned char>(cmd[i])))
    ++i;
  size_t end = n;
  while(end > i && std::isspace(static_cast<unsigned char>(cmd[end - 1])))
    --end;
  return cmd.substr(i, end - i);
  }

} // namespace

int BridgeHost::protocolVersion() {
  return ProtocolVersion;
  }

const std::unordered_map<std::string_view,AiBridge::Impl::HandlerEntry>& AiBridge::Impl::messageHandlers() {
  static const std::unordered_map<std::string_view,HandlerEntry> kHandlers = {
    {"ping", {false, [](Impl& self, World*, const rapidjson::Value&, std::string_view req) {
      self.send(JsonWriter("pong").str("req",req).finish());
      }}},
    {"chronicle", {false, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view req) {
      const auto found = self.chronicleCallbacks.find(req);
      if(found!=self.chronicleCallbacks.end()) {
        auto callback = std::move(found->second);
        self.chronicleCallbacks.erase(found);
        callback(parseChronicle(doc));
        }
      }}},
    {"fate_card", {false, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view req) {
      const auto found = self.fateCardCallbacks.find(req);
      if(found!=self.fateCardCallbacks.end()) {
        auto callback = std::move(found->second);
        self.fateCardCallbacks.erase(found);
        callback(parseFateCard(doc));
        }
      }}},
    {"player_pose", {false, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      auto* pl = world!=nullptr ? world->player() : nullptr;
      const auto pose = JsonRead::str(doc,"pose");
      const bool valid = pose=="kneel" || pose=="none";
      const bool ok = pl!=nullptr && valid && pl->setPlayerPose(pose=="kneel","server none");
      self.sendResult(req,ok,"player_pose requires an available hero and pose kneel or none");
      }}},
    {"svm_mode", {false, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view) {
      self.replaceSvm = JsonRead::boolean(doc,"replace",false);
      }}},
    {"memory", {false, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view) {
      self.session.onMemory(JsonRead::str(doc,"branch"),JsonRead::integer(doc,"seq",self.session.seq()));
      }}},
    {"debug", {false, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      const auto cmd = JsonRead::str(doc,"cmd");
      if(cmd=="dialogs" || cmd=="choices" || cmd=="choose" || cmd=="eval" || cmd=="check" || cmd=="talk" ||
         cmd=="menu" || cmd=="menu_pick" || cmd=="triggers")
        self.onDialogDebug(world,doc); else
        self.onDebug(doc);
      }}},
    {"graph_patch", {false, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view req) {
      // patches don't need a world: names are checked when there is one
      auto errors = self.applyPatch(doc);
      std::string all;
      for(const auto& e : errors)
        all += (all.empty() ? "" : "; ") + e;
      if(!req.empty())
        self.sendResult(req,errors.empty(),all);
      }}},
    {"threat_control", {false, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      // the server's behavioral model decides threats to free npc's first (held from the scripts)
      if(doc.HasMember("hold"))
        self.observer.setHoldThreats(JsonRead::boolean(doc,"hold",false));
      if(doc.HasMember("deeds"))
        self.observer.setHoldDeeds(JsonRead::boolean(doc,"deeds",false));
      if(doc.HasMember("bandits"))
        self.observer.setHoldBandits(world,JsonRead::boolean(doc,"bandits",false));
      }}},

    {"attach", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      std::string err;
      const bool  ok = self.ctrl.attach(*world,JsonRead::str(doc,"npc"),err);
      self.sendResult(req,ok,err);
      }}},
    {"body_watch", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onWatch(*world,doc,[&self](std::string_view r, bool ok, std::string_view err, std::string_view val) {
        self.sendResult(r,ok,err,val);
        });
      }}},
    {"body_acquire", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,
        [&self](const Npc&, std::string_view sym) { return self.ctrl.isAttached(sym) || self.observer.isActing(sym); },
        [&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"body_goal", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,{},[&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"body_action", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,{},[&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"body_heartbeat", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,{},[&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"body_release", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,{},[&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"body_disconnect", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,{},[&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"body_control_status", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,{},[&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"body_events", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.body.onControl(*world,doc,{},[&self](std::string&& s) { self.send(std::move(s)); },
        [&self](std::string_view r, bool ok, std::string_view err, std::string_view val) { self.sendResult(r,ok,err,val); });
      }}},
    {"detach", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      std::string err;
      const bool  ok = self.ctrl.detach(*world,JsonRead::str(doc,"npc"),"server",err);
      self.sendResult(req,ok,err);
      }}},
    {"action", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.ctrl.action(*world,doc);
      }}},
    {"snapshot", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      // any npc since v7: attached ones on the next tick, free ones at once
      if(!self.ctrl.requestSnapshot(*world,JsonRead::str(doc,"npc")))
        Log::e("[ai] snapshot of unknown npc: ",JsonRead::str(doc,"npc"));
      }}},
    {"story_spawn", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      std::string err;
      const int   made = self.story.spawn(*world,doc,err);
      self.sendResult(req,made>0,err,std::to_string(made));
      }}},
    {"story_watch", {true, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view) {
      self.story.watch(doc);
      }}},
    {"story_nearby", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      auto list = self.story.nearby(*world,doc);
      self.sendResult(req,!list.empty(),"no npc " + std::string(JsonRead::str(doc,"npc")),list);
      }}},
    {"story_state", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      self.sendResult(req,true,"",self.story.state(*world,doc));
      }}},
    {"npc_chests", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      // v28: the npc's chests and what lies in them
      if(Npc* npc = npcBySymbol(*world,JsonRead::str(doc,"npc")))
        self.sendResult(req,true,"",NpcChests::of(*world,*npc)); else
        self.sendResult(req,false,"no npc " + std::string(JsonRead::str(doc,"npc")));
      }}},
    {"story_people", {true, [](Impl& self, World* world, const rapidjson::Value&, std::string_view req) {
      self.sendResult(req,true,"",self.story.people(*world));
      }}},
    {"story_tag", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      const int found = self.story.tag(*world,doc);
      self.sendResult(req,true,"",std::to_string(found));
      }}},
    {"story_eval", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.onStoryEval(*world,doc);
      }}},
    {"story_program", {true, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view req) {
      // the program a dialog's function runs now (v23), or the scripts' own (`own`, v25), for the director to edit
      std::string err;
      auto json = self.graph.program(JsonRead::str(doc,"node"),JsonRead::str(doc,"part"),
                                     JsonRead::boolean(doc,"own",false),err);
      self.sendResult(req,!json.empty(),err,json);
      }}},
    {"story_npc", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      // v34: a character of the director's, made once (docs/director.md, stage 2, layer 2)
      std::string err;
      auto        value = StoryCast::npc(*world,doc,err);
      self.sendResult(req,!value.empty(),err,value);
      }}},
    {"story_effect", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      bool farFight = false;
      if(auto effects = doc.FindMember("effects"); effects!=doc.MemberEnd() && effects->value.IsArray())
        for(const auto& effect:effects->value.GetArray())
          farFight = farFight || JsonRead::str(effect,"do")=="knockout" || JsonRead::str(effect,"do")=="wound";
      if(auto* npc = npcBySymbol(*world,JsonRead::str(doc,"npc"));
         !farFight && npc!=nullptr && BodyController::owns(*npc)) {
        BodyController::takeover(*npc,"story_takeover");
        if(BodyController::owns(*npc)) {
          self.sendResult(req,false,"body control is releasing at a safe boundary; retry story effect");
          return;
          }
        }
      std::string err, value;
      const bool  ok = self.story.effects(*world,doc,err,value);
      self.sendResult(req,ok,err,value);
      }}},
    {"raise_dead", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      std::string err;
      const bool  ok = self.onRaiseDead(*world,doc,err);
      self.sendResult(req,ok,err);
      }}},
    {"npc_act", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.observer.act(*world,doc);
      }}},
    {"npc_view", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      auto it = doc.FindMember("npcs");
      if(it==doc.MemberEnd())
        self.sendResult(req,false,"no npcs"); else
        self.sendResult(req,true,"",self.view.views(*world,it->value));
      }}},
    {"routine", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.observer.routine(*world,doc);
      }}},
    {"hold_verdict", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.observer.verdict(*world,doc);
      }}},
    {"beast", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view req) {
      std::string err;
      const bool  ok = self.beasts.command(*world,doc,err);
      self.sendResult(req,ok,err);
      }}},
    {"say", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      const auto sym = JsonRead::str(doc,"npc");
      self.speech.onSay(*world,doc,self.ctrl.find(*world,sym));
      }}},
    {"chat_text", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onChatText(*world,doc);
      }}},
    {"ptt_audio", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onPttAudio(*world,doc,Application::tickCount());
      }}},
    {"say_audio", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onSayAudio(*world,doc);
      }}},
    {"say_end", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onSayAudio(*world,doc);
      }}},
    {"say_face", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onSayFace(*world,doc);
      }}},
    {"chat_status", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onChatStatus(*world,doc);
      }}},
    {"feat_toast", {true, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view) {
      self.speech.onFeatToast(doc);
      }}},
    {"transcript", {true, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view) {
      self.speech.onTranscript(doc);
      }}},
    {"hush", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onHush(*world,doc);
      }}},
    {"deal_show", {true, [](Impl& self, World* world, const rapidjson::Value& doc, std::string_view) {
      self.speech.onDealShow(*world,doc);
      }}},
    {"deal_hide", {true, [](Impl& self, World*, const rapidjson::Value& doc, std::string_view) {
      self.speech.onDealHide(JsonRead::str(doc,"deal"));
      }}},
    };
  return kHandlers;
  }

AiBridge::Impl::Impl() {
  const char* envUrl = std::getenv("GOTHIC_AI_URL");
  url = (envUrl!=nullptr && envUrl[0]!='\0') ? envUrl : DefaultUrl;

  bindHost();

  ix::initNetSystem();
  ws.setUrl(url);
  ws.setMinWaitBetweenReconnectionRetries(500);
  ws.setMaxWaitBetweenReconnectionRetries(3000);
  ws.setOnMessageCallback([this](const ix::WebSocketMessagePtr& msg) {
    // websocket thread: hand over to the main thread
    Inbound in;
    switch(msg->type) {
      case ix::WebSocketMessageType::Open:
        in.kind = Inbound::Open;
        break;
      case ix::WebSocketMessageType::Close:
        in.kind = Inbound::Close;
        in.text = msg->closeInfo.reason;
        break;
      case ix::WebSocketMessageType::Error:
        in.kind = Inbound::Error;
        in.text = msg->errorInfo.reason;
        break;
      case ix::WebSocketMessageType::Message:
        in.kind = Inbound::Message;
        in.text = msg->str;
        break;
      default:
        return;
      }
    std::lock_guard<std::mutex> guard(sync);
    if(inbound.size()>=MaxInboundQueue) {
      inboundOverflowLogged = true;
      if(in.kind==Inbound::Message)
        return;
      if(!inbound.empty() && inbound.back().kind==Inbound::Message)
        inbound.pop_back();
      }
    inbound.push_back(std::move(in));
    });
  ws.start();
  Log::i("[ai] bridge started, server: ",url);
  }

AiBridge::Impl::~Impl() {
  debugTimer.stop();
  bodyTimer.stop();
  unbindHost();
  BodyObservations::disable();
  speech.shutdown();
  ws.stop();
  ix::uninitNetSystem();
  }

void AiBridge::Impl::onTick(uint64_t /*dt*/) {
  FrameProfile::Scope timing(FrameProfile::Zone::AiBridge);
  BodyController::pause(GameHost::inst().isPaused());
  BodyController::pumpWatchdogs();
  body.finishReset(GameHost::inst().activeWorld());
  std::vector<Inbound> queue;
  bool overflowed = false;
  {
    std::lock_guard<std::mutex> guard(sync);
    queue.swap(inbound);
    overflowed = std::exchange(inboundOverflowLogged,false);
    }
  if(overflowed)
    Log::e("[ai] inbound queue reached cap (",MaxInboundQueue,"); excess messages dropped");
  World* world = GameHost::inst().activeWorld();
  while(!deferredInbound.empty()) {
    Inbound in = std::move(deferredInbound.front());
    deferredInbound.pop_front();
    processInbound(world,in);
    }
  for(auto& in:queue)
    processInbound(world,in);

  if(world!=nullptr) {
    // A region crossing keeps the same session and NPCs. A second world_loaded
    // would invalidate them on the server. Retry this snapshot if the send fails.
    if(connected && world->hasJoinedPass() && reportedWorld!=world->storyWorld()) {
      if(auto* hero=world->player())
        if(ws.sendText(ctrl.buildSnapshot(*world,*hero,"PC_HERO","",false,true)).success)
          reportedWorld=world->storyWorld();
      }
    const bool hasScript = world->rules().storyHost()!=nullptr;
    if(deathScan.hasPending()) {
      const auto newlyDead = deathScan.drain(*world);
      if(!newlyDead.empty()) {
        if(hasScript)
          triggers.onDeaths(*world,newlyDead);
        if(connected)
          story.onDeaths(*world,newlyDead);
        }
      }
    ctrl.tick(*world);
    beasts.tick(*world,connected || Bench::isActive());  // gated when disconnected/not on bench and no wolves are active
    if(hasScript)
      triggers.tick(*world,false);  // the director's story goes on without the server too
    if(connected) {
      observer.tick(*world);
      view.tick(*world);
      story.tick(*world,false);
      // Samples are taken by SimulationStep after world/player/animation updates. This bridge
      // callback precedes those updates, so transport sends the previous completed sample here.
      body.flushTelemetry(ws.bufferedAmount(),
                          [this](std::string&& s) { return ws.sendText(s).success; },
                          [this](std::string&& s) { send(std::move(s)); });
      }
    speech.tick(*world,Application::tickCount());
    if(hasScript)
      necro.tick(*world);
    fate.tick(*world,necro.active());
    }
  speech.tickChat(necro.hidesChat());
  }

void AiBridge::Impl::processInbound(World* world, Inbound& in) {
  switch(in.kind) {
    case Inbound::Open:
      replaceSvm = false;
      body.onReconnect(world);
      connected = true;
      lastError.clear();
      Log::i("[ai] connected to ",url);
      {
        JsonWriter hello("hello");
        hello.integer("protocol",ProtocolVersion)
             .str("client","jivat-ai-bridge")
             .str("codepage","utf-8")
             .raw("body_net",BodyEnginePolicy::netStatusJson());
        ModBridge::appendHelloWorldPack(hello,world);
        send(hello.finish());
        }
      session.onReconnect([this](std::string&& s) { send(std::move(s)); });
      refreshChronicle();
      if(world!=nullptr) {
        sendWorld("world_loaded",world);
        sendModCatalog(world);
        }
      break;
    case Inbound::Close:
    case Inbound::Error:
      deferredInbound.clear();
      speech.onDisconnect();
      replaceSvm = false;
      body.onDisconnect();
      if(connected) {
        Log::i("[ai] disconnected: ",in.text);
        GameHost::inst().onPrint("Связь с ИИ-сервером потеряна");
        // nobody drives the npc's anymore: hand them back to their routines, threats to their scripts
        if(world!=nullptr) {
          if(auto* pl = world->player())
            pl->setPlayerPose(false,"disconnect");
          ctrl.detachAll(*world,"server_disconnected");
          observer.releaseAll(*world);
          beasts.releaseAll(*world);
          }
        observer.setHoldThreats(false);
        observer.setHoldDeeds(false);
        observer.setHoldBandits(nullptr,false);
        }
      else if(in.kind==Inbound::Error && in.text!=lastError) {
        Log::i("[ai] connection failed: ",in.text);
        }
      connected = false;
      for(auto& [req,callback]:std::exchange(chronicleCallbacks,{}))
        callback({});
      for(auto& [req,callback]:std::exchange(fateCardCallbacks,{}))
        callback({});
      GameHost::inst().setChronicle({});
      if(in.kind==Inbound::Error)
        lastError = in.text;
      break;
    case Inbound::Message:
      handle(world,in.text);
      break;
    }
  }

std::string_view AiBridge::Impl::npcOwner(const Npc& npc, std::string_view symbol) const {
  if(ctrl.isAttached(symbol))
    return "attached";
  if(BodyController::owns(npc))
    return "body";
  return {};
  }

void AiBridge::Impl::handle(World* world, const std::string& text) {
  rapidjson::Document doc;
  doc.Parse<rapidjson::kParseValidateEncodingFlag>(text.data(),text.size());
  if(doc.HasParseError() || !doc.IsObject()) {
    Log::e("[ai] malformed message: ",text);
    return;
    }

  const auto type = JsonRead::str(doc,"type");
  const auto req  = JsonRead::str(doc,"req");

  const auto& handlers = messageHandlers();
  const auto  it       = handlers.find(type);
  if(it==handlers.end()) {
    if(world==nullptr)
      sendResult(req,false,"no world loaded"); else
      sendResult(req,false,"unknown message type: " + std::string(type));
    return;
    }
  if(it->second.needsWorld && world==nullptr) {
    if(type=="action")
      send(JsonWriter("action_result")
             .str("id",JsonRead::str(doc,"id"))
             .str("npc",JsonRead::str(doc,"npc"))
             .str("status","rejected")
             .str("detail","no world loaded")
             .finish()); else
      sendResult(req,false,"no world loaded");
    return;
    }
  it->second.fn(*this,world,doc,req);
  }

void AiBridge::Impl::pumpBodyControl() {
  // MainWindow does not tick the world while paused. The application timer still runs on the
  // same main thread, so pause and wall timeout invalidate pending commands without simulation.
  if(GameHost::inst().loadState()!=GameHost::LoadState::Idle)
    return;
  BodyController::pause(GameHost::inst().isPaused());
  BodyController::pumpWatchdogs();
  body.finishReset(GameHost::inst().activeWorld());
  if(!GameHost::inst().isPaused())
    return;
  std::vector<Inbound> fresh;
  bool overflowed = false;
  {
    std::lock_guard<std::mutex> guard(sync);
    fresh.swap(inbound);
    overflowed = std::exchange(inboundOverflowLogged,false);
    }
  if(overflowed)
    Log::e("[ai] inbound queue reached cap (",MaxInboundQueue,"); excess messages dropped");
  std::vector<Inbound> bodyQueue;
  for(auto& item : fresh) {
    bool isBody = false;
    if(item.kind==Inbound::Message) {
      rapidjson::Document msg;
      msg.Parse(item.text.c_str(),item.text.size());
      isBody = !msg.HasParseError() && msg.IsObject() && JsonRead::str(msg,"type").starts_with("body_");
      }
    if(item.kind!=Inbound::Message || isBody) {
      bodyQueue.push_back(std::move(item));
      } else if(deferredInbound.size()<MaxInboundQueue) {
      deferredInbound.push_back(std::move(item));
      }
    }
  // Reply to body requests and close the transport during pause; legacy gameplay commands keep
  // their existing behavior of waiting for the next world tick.
  auto* world = GameHost::inst().activeWorld();
  for(auto& in:bodyQueue)
    processInbound(world,in);
  }

void AiBridge::Impl::send(std::string&& text) {
  if(!connected)
    return;
  if(ws.bufferedAmount()>=MaxTelemetryBufferedBytes && isDroppableTelemetry(text))
    return;
  ws.sendText(text);
  }

std::vector<std::string> AiBridge::Impl::applyPatch(const rapidjson::Value& msg) {
  std::vector<std::string> errors;
  if(JsonRead::boolean(msg,"replace",false)) {
    graph.clear();
    triggers.clear();
    runtime.clear();
    }
  auto it = msg.FindMember("ops");
  if(it==msg.MemberEnd() || !it->value.IsArray())
    return errors;
  size_t i = 0;
  for(auto& op : it->value.GetArray()) {
    std::string err = !op.IsObject()                         ? std::string("not an object")
                    : JsonRead::str(op,"op")=="trigger" ? triggers.apply(op)
                                                             : graph.applyOp(op);
    if(!err.empty()) {
      errors.push_back("op " + std::to_string(i) + ": " + err);
      Log::e("[story] patch op ",i,": ",err);
      }
    ++i;
    }
  Log::i("[story] patch: ",i," operation(s), ",errors.size()," rejected; ",graph.summary(),"; ",triggers.status());
  return errors;
  }

void AiBridge::Impl::sendResult(std::string_view req, bool ok, std::string_view err, std::string_view value) {
  JsonWriter j("result");
  j.str("req",req).boolean("ok",ok);
  if(!ok)
    j.str("error",err);
  if(!value.empty())
    j.raw("value",value);
  send(j.finish());
  }

bool AiBridge::Impl::onRaiseDead(World& world, const rapidjson::Value& msg, std::string& err) {
  const auto symbol = AiNpc::upper(JsonRead::str(msg,"npc"));
  Npc*       npc    = npcBySymbol(world,symbol);
  if(npc==nullptr) {
    err = "no npc " + symbol;
    return false;
    }
  Necromancy::Card card;
  if(auto it = msg.FindMember("card"); it!=msg.MemberEnd() && it->value.IsObject()) {
    card.image = std::string(JsonRead::str(it->value,"image"));
    card.title = JsonRead::str(it->value,"title");
    card.text  = JsonRead::str(it->value,"text");
    }
  auto spell = AiNpc::upper(JsonRead::str(msg,"spell"));
  if(spell.empty())
    spell = "SPL_SKULL";
  return necro.start(world,*npc,std::move(card),std::move(spell),err);
  }

void AiBridge::Impl::onStoryEval(World& world, const rapidjson::Value& msg) {
  // Evaluate the director's expressions with self = the NPC and other = the hero.
  const auto req = JsonRead::str(msg,"req");
  Npc*       npc = npcBySymbol(world,JsonRead::str(msg,"npc"));
  auto       it  = msg.FindMember("exprs");
  if(npc==nullptr || it==msg.MemberEnd() || !it->value.IsArray()) {
    sendResult(req,false,npc==nullptr ? "no npc " + std::string(JsonRead::str(msg,"npc")) : "no exprs");
    return;
    }
  JsonBuilder out;
  out.startArray();
  for(const auto& e : it->value.GetArray()) {
    std::string value, err;
    if(!graph.evaluate(world,npc,e,value,err))
      value = "null";
    out.rawItem(value);
    }
  out.endArray();
  sendResult(req,true,"",out.view());
  }

void AiBridge::Impl::sendWorld(std::string_view type, World* world) {
  if(world==nullptr)
    return;
  reportedWorld=world->storyWorld();
  send(JsonWriter(type).str("world",reportedWorld).finish());
  }

bool AiBridge::Impl::onConsoleCommand(std::string_view cmd, std::string& reply) {
  auto args = split(cmd);
  if(args.empty() || AiNpc::lower(args[0])!="ai")
    return false;

  World*     world = GameHost::inst().activeWorld();
  const auto sub   = args.size()>1 ? AiNpc::lower(args[1]) : std::string("status");

  if(sub=="status") {
    reply  = std::string(connected ? "connected to " : "NOT connected to ") + url;
    reply += "; " + ctrl.status(world);
    reply += "; " + graph.status();
    reply += "; " + triggers.status();
    reply += "; necro " + necro.status();
    reply += "; fate " + fate.status();
    reply += "; " + beasts.status();
    return true;
    }

  if(world==nullptr) {
    reply = "no world loaded";
    return true;
    }

  std::string err;
  if(sub=="attach" && args.size()>2) {
    if(ctrl.attach(*world,args[2],err))
      reply = "attached " + args[2] + (connected ? "" : " (server is not connected!)"); else
      reply = err;
    return true;
    }
  if(sub=="detach") {
    if(args.size()>2) {
      reply = ctrl.detach(*world,args[2],"console",err) ? "detached " + args[2] : err;
      } else {
      ctrl.detachAll(*world,"console");
      reply = "detached all";
      }
    return true;
    }

  if((sub=="follow" || sub=="stop") && args.size()>2) {
    // ai follow|stop <npc>: the attached one goes with the hero, or stays, as the server's npc_act tells it
    rapidjson::Document msg(rapidjson::kObjectType);
    auto& alloc = msg.GetAllocator();
    msg.AddMember("id","console",alloc);
    msg.AddMember("npc",rapidjson::Value(args[2].c_str(),alloc),alloc);
    msg.AddMember("action",rapidjson::Value(sub.c_str(),alloc),alloc);
    ctrl.action(*world,msg);
    reply = sub + " " + args[2] + "; " + ctrl.status(world);
    return true;
    }

  if(sub=="necro" && args.size()>2) {
    // ai necro <npc> [spell] [picture]: the necromancer's answer without the server (docs/xardas-wrath.md)
    Npc* npc = npcBySymbol(*world,AiNpc::upper(args[2]));
    if(npc==nullptr) {
      reply = "no npc " + args[2];
      return true;
      }
    Necromancy::Card card;
    card.image = args.size()>4 ? args[4] : "";
    card.title = "Конец";
    const auto spell = args.size()>3 ? AiNpc::upper(args[3]) : std::string("SPL_SKULL");
    reply = necro.start(*world,*npc,std::move(card),spell,err) ? "necro " + spell : err;
    return true;
    }
  if(sub=="fate" && args.size()>2) {
    // ai fate death|wrath|finale: the final card as that ending asks for it (docs/achievements.md)
    fate.finish(*world,AiNpc::lower(args[2]),false);
    reply = "fate " + fate.status();
    return true;
    }
  if(sub=="beast" && args.size()>2) {
    // ai beast listen|calm|sit|flee|attack|resume [ms]: the word on the wolf nearest the hero (docs/beasts.md),
    // without the server; sit is calm sitting down
    const auto what = AiNpc::lower(args[2]);
    const auto ms   = args.size()>3 ? int64_t(std::atoll(args[3].c_str())) : int64_t(0);
    reply = beasts.console(*world,what=="sit" ? "calm" : what,ms,what=="sit");
    return true;
    }
  if(sub=="ptt" && args.size()>2) {
    // the T key without a keyboard (the test bench): ai ptt start [<wav> said for the hero] | stop | cancel
    const auto state = AiNpc::lower(args[2]);
    if(state!="start" && state!="stop" && state!="cancel") {
      reply = "usage: ai ptt start [<wav>] | stop | cancel";
      return true;
      }
    std::string_view audio;
    if(state=="start" && args.size()>3)
      audio = tailAfterTokens(cmd,3);
    speech.sendPtt(state=="start" ? "ptt_start" : (state=="stop" ? "ptt_stop" : "ptt_cancel"),audio);
    reply = connected ? "ptt " + state : "ptt " + state + " (server is not connected!)";
    return true;
    }

  if(sub=="dialogs" && args.size()>2) {
    Npc* npc = npcBySymbol(*world,AiNpc::upper(args[2]));
    if(npc==nullptr) {
      reply = "no npc " + args[2];
      return true;
      }
    reply = args[2] + " offers:";
    for(const auto& id : graph.offered(*world,*npc))
      reply += " " + id;
    return true;
    }
  if(sub=="skip" && args.size()>2) {
    // its important dialogs count as told, as `debug skip_important` does: a shot's npc does not stop the hero
    Npc* npc = npcBySymbol(*world,AiNpc::upper(args[2]));
    Npc* pl  = world->player();
    if(npc==nullptr || pl==nullptr || npc==pl) {
      reply = "no npc " + args[2];
      return true;
      }
    if(auto* sh = world->rules().storyHost())
      sh->skipImportantInfos(*npc,*pl);
    reply = "skipped " + args[2];
    return true;
    }

  if(sub=="cue" && args.size()>3) {
    // ai cue <npc|player> <gesture> [L|R]: a facial gesture of its own head now (flash, doubt, smirk...: the cues of
    // its face profile); a one-sided one without a side goes on a side by the seed
    Npc* npc = AiNpc::lower(args[2])=="player" ? world->player() : npcBySymbol(*world,AiNpc::upper(args[2]));
    const auto side = args.size()>4 ? AiNpc::upper(args[4]) : std::string();
    if(npc==nullptr || (!side.empty() && side!="L" && side!="R")) {
      reply = npc==nullptr ? "no npc " + args[2] : "the side is L or R";
      return true;
      }
    reply = npc->startCue(args[3],side.empty() ? char(0) : side[0])
              ? "cue " + args[3] + (side.empty() ? "" : " " + side)
              : "no gesture " + args[3] + " on its head (an own head with cues in its face profile)";
    return true;
    }

  if(sub=="leak" && args.size()>4) {
    // ai leak <npc|player> <felt> <upper|lower>: a leak of the felt emotion on its own head now, as a line that hides
    // a lie, with the liar's two blinks after it
    Npc* npc = AiNpc::lower(args[2])=="player" ? world->player() : npcBySymbol(*world,AiNpc::upper(args[2]));
    const auto half = AiNpc::lower(args[4]);
    if(npc==nullptr || (half!="upper" && half!="lower")) {
      reply = npc==nullptr ? "no npc " + args[2] : "the half is upper or lower";
      return true;
      }
    const auto felt = AiNpc::lower(args[3]);
    reply = npc->startLeak(felt,half=="lower")
              ? "leak " + felt + " " + half
              : "no leak " + args[3] + " " + half + " on its head (an own head with leaks in its face profile)";
    return true;
    }

  reply = "usage: ai status | ai attach <npc> | ai detach [npc] | ai follow|stop <npc> | ai dialogs <npc> | ai skip <npc> | ai ptt start [<wav>]|stop|cancel"
          " | ai cue <npc> <gesture> [L|R] | ai leak <npc> <felt> <upper|lower>";
  return true;
  }

AiBridge::AiBridge() {
  activeBridge = this;
  stuck = StuckLogger::fromEnvironment();
  const char* env = std::getenv("GOTHIC_AI");
  if(env!=nullptr && std::string_view(env)=="0") {
    Log::i("[ai] bridge disabled (GOTHIC_AI=0)");
    return;
    }
  impl = std::make_unique<Impl>();
  }

AiBridge::~AiBridge() {
  activeBridge = nullptr;
  }

void AiBridge::requestChronicle(std::function<void(const ChronicleData&)> callback) {
  if(activeBridge==nullptr || activeBridge->impl==nullptr || !activeBridge->impl->connected) {
    callback({});
    return;
    }
  auto& bridge = *activeBridge->impl;
  const auto req = "chronicle:"+std::to_string(++bridge.chronicleRequests);
  bridge.chronicleCallbacks.emplace(req,std::move(callback));
  bridge.send(JsonWriter("chronicle_get").str("req",req).finish());
  }

void AiBridge::requestFateCard(std::string kind, std::string killer, std::string name,
                               std::function<void(const FateCard&)> callback) {
  if(activeBridge==nullptr || activeBridge->impl==nullptr || !activeBridge->impl->connected) {
    callback({});
    return;
    }
  auto& bridge = *activeBridge->impl;
  const auto req = "fate_card:"+std::to_string(++bridge.fateCardRequests);
  bridge.fateCardCallbacks.emplace(req,std::move(callback));
  bridge.send(JsonWriter("fate_end").str("req",req).str("kind",kind).str("killer",killer)
                .str("name",name).finish());
  }
