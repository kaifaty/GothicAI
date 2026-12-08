#include <Tempest/Application>
#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "game/bodyobservations.h"
#include "game/bodycontroller.h"
#include "game/bodyenginepolicy.h"
#include "game/gamehost.h"
#include "game/herodeed.h"
#include "game/serialize.h"
#include "game/storyscripthost.h"
#include "commandline.h"
#include "physics/physicsnoise.h"
#include "utils/ascii.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldsound.h"
#include "npcchests.h"
#include "frameprofile.h"

#include "storycast.h"
#include "storygraph/exprjson.h"
#include "stucklogger.h"
#include "jsonread.h"
#include "jsonwriter.h"
#include "linecues.h"
#include "modbridge.h"
#include "npcfind.h"
#include "voicebuffer.h"
#include "base64.h"
#include "world/benchhooks.h"

#include "aibridge_impl.h"

using namespace Tempest;

namespace {

constexpr int         ProtocolVersion = 68;
AiBridge*             activeBridge = nullptr;
constexpr const char* DefaultUrl      = "ws://127.0.0.1:47817";

constexpr uint32_t    AddressedTail   = 3000;  // a voice may last this much longer than its subtitle time
constexpr uint32_t    MoodHoldMs      = 2000;  // the face of a line stays this long after it, then fades (a second)

// the face of the game's heads for a mood of a line (v9)
std::string_view moodFace(std::string_view mood) {
  if(mood=="neutral")  return "S_NEUTRAL";
  if(mood=="friendly") return "S_FRIENDLY";
  if(mood=="angry")    return "S_ANGRY";
  if(mood=="hostile")  return "S_HOSTILE";
  if(mood=="afraid")   return "S_FRIGHTENED";
  if(mood=="pain")     return "T_HURT";
  return "";
  }

std::string lower(std::string_view s) {
  std::string r(s);
  for(auto& c:r)
    c = GothicText::asciiLower(c);
  return r;
  }

std::string upperSymbol(std::string_view s) {
  std::string r(s);
  for(auto& c:r)
    c = GothicText::asciiUpper(c);
  return r;
  }

// listening to the hero's voice, thinking of an answer (tickListener)
constexpr float    ListenRange  = 1500;   // cm: who listens to the hero's voice is this near (talk.py PARTNER_CM)
constexpr float    ListenFront  = 0.34f;  // ...and in front of him (cos of 70 degrees), unless he looks at it
constexpr uint64_t ListenAfter  = 4000;   // ms after the key: it listens on until the final transcript, at most
constexpr uint64_t ThinkVoice   = 2500;   // ms after the text is done (idle): the voice may come that late

std::vector<std::string> split(std::string_view s) {
  std::vector<std::string> ret;
  std::istringstream       in{std::string(s)};
  std::string              tok;
  while(in >> tok)
    ret.push_back(tok);
  return ret;
  }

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
    inbound.push_back(std::move(in));
    });
  ws.start();
  Log::i("[ai] bridge started, server: ",url);
  }

AiBridge::Impl::~Impl() {
  bodyTimer.stop();
  unbindHost();
  BodyObservations::disable();
  voices.clear();  // before the game's sound device goes
  chat.reset();
  ws.stop();
  ix::uninitNetSystem();
  }

void AiBridge::Impl::onTick(uint64_t /*dt*/) {
  BodyController::pause(GameHost::inst().isPaused());
  BodyController::pumpWatchdogs();
  finishBodyReset(GameHost::inst().activeWorld());
  std::vector<Inbound> queue;
  World* world = nullptr;
  {
    FrameProfile::Scope timing(FrameProfile::Zone::AiBridge);
    {
      std::lock_guard<std::mutex> guard(sync);
      queue.swap(inbound);
      }
    world = GameHost::inst().activeWorld();
    for(auto& in:queue)
      processInbound(world,in);
    }

  if(world!=nullptr) {
    const bool hasScript = world->rules().storyHost()!=nullptr;
    ctrl.tick(*world);
    beasts.tick(*world);  // its reports go nowhere without the server; the console drives it then
    if(hasScript)
      triggers.tick(*world);  // the director's story goes on without the server too
    if(connected) {
      observer.tick(*world);
      view.tick(*world);
      story.tick(*world);
      // Samples are taken by SimulationStep after world/player/animation updates. This bridge
      // callback precedes those updates, so transport sends the previous completed sample here.
      // A slow socket leaves rows in the bounded builder queue: its counters expose overflow.
      // Do not keep appending this optional stream to IXWebSocket's unbounded transmit buffer.
      if(BodyObservations::enabled() && BodyObservations::queuedCount()>0 && ws.bufferedAmount()<65536) {
        auto packet = BodyObservations::drainJson();
        if(ws.sendText(JsonWriter("body_observations").raw("packet",packet).finish()).success)
          BodyObservations::markDrainedSent();
        }
      if(BodyObservations::enabled() && ws.bufferedAmount()<65536) {
        auto events = BodyController::drainJson();
        // The controller event queue is bounded and shared with the runner encoder.
        rapidjson::Document envelope;
        envelope.Parse(events.c_str(),events.size());
        if(envelope.HasMember("events") && !envelope["events"].Empty())
          send(std::move(events));
        for(auto& report:BodyController::drainPolicyJson())
          send(std::move(report));
        }
      }
    playerVoice.tick(Application::tickCount());
    tickVoices(*world);
    tickDeal(*world);
    tickListener(*world);
    tickAddressed(*world);
    if(hasScript)
      necro.tick(*world);
    fate.tick(*world,necro.active());
    }
  ensureChat();
  chat->setHidden(necro.hidesChat());
  chat->tick();
  }

void AiBridge::Impl::processInbound(World* world, Inbound& in) {
  switch(in.kind) {
    case Inbound::Open:
      replaceSvm = false;
      // Reconnection invalidates old requests immediately, while an old owner's current locked
      // animation reaches its safe boundary before observation IDs are reset.
      BodyController::disconnect("");
      bodyResetPending = true;
      finishBodyReset(world);
      BodyController::pause(GameHost::inst().isPaused());
      connected = true;
      lastError.clear();
      Log::i("[ai] connected to ",url);
      {
        JsonWriter hello("hello");
        hello.integer("protocol",ProtocolVersion)
             .str("client","opengothic-ai-bridge")
             .str("codepage","utf-8")
             .raw("body_net",BodyEnginePolicy::netStatusJson());
        ModBridge::appendHelloWorldPack(hello,world);
        send(hello.finish());
      }
      session.reason = "connect";
      sendSession();
      refreshChronicle();
      if(world!=nullptr) {
        sendWorld("world_loaded",world);
        sendModCatalog(world);
        }
      break;
    case Inbound::Close:
    case Inbound::Error:
      playerVoice.finish();
      replaceSvm = false;
      BodyController::disconnect("");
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
        if(chat!=nullptr)
          chat->hideDeal("");  // nobody is there to carry it out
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

std::string_view AiBridge::Impl::npcOwner(std::string_view symbol) const {
  if(ctrl.isAttached(symbol))
    return "attached";
  if(auto world = GameHost::inst().activeWorld()) {
    if(auto npc = npcBySymbol(*world,symbol); npc!=nullptr && BodyController::owns(*npc))
      return "body";
    }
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

  if(type=="ping") {
    send(JsonWriter("pong").str("req",req).finish());
    return;
    }
  if(type=="chronicle") {
    const auto found = chronicleCallbacks.find(std::string(req));
    if(found!=chronicleCallbacks.end()) {
      auto callback = std::move(found->second);
      chronicleCallbacks.erase(found);
      callback(parseChronicle(text));
      }
    return;
    }
  if(type=="fate_card") {
    const auto found = fateCardCallbacks.find(std::string(req));
    if(found!=fateCardCallbacks.end()) {
      auto callback = std::move(found->second);
      fateCardCallbacks.erase(found);
      callback(parseFateCard(text));
      }
    return;
    }
  if(type=="player_pose") {
    auto* pl = world!=nullptr ? world->player() : nullptr;
    const auto pose = JsonRead::str(doc,"pose");
    const bool valid = pose=="kneel" || pose=="none";
    const bool ok = pl!=nullptr && valid && pl->setPlayerPose(pose=="kneel","server none");
    sendResult(req,ok,"player_pose requires an available hero and pose kneel or none");
    return;
    }
  if(type=="svm_mode") {
    replaceSvm = JsonRead::boolean(doc,"replace",false);
    return;
    }
  if(type=="memory") {
    if(JsonRead::str(doc,"branch")==session.branch) {
      session.seq = JsonRead::integer(doc,"seq",session.seq);
      updateSaveRecord();
      }
    return;
    }
  if(type=="debug") {
    const auto cmd = JsonRead::str(doc,"cmd");
    if(cmd=="dialogs" || cmd=="choices" || cmd=="choose" || cmd=="eval" || cmd=="check" || cmd=="talk" ||
       cmd=="menu" || cmd=="menu_pick" || cmd=="triggers")
      onDialogDebug(world,doc); else
      onDebug(doc);
    return;
    }
  if(type=="graph_patch") {
    // patches don't need a world: names are checked when there is one
    auto errors = applyPatch(doc);
    std::string all;
    for(auto& e : errors)
      all += (all.empty() ? "" : "; ") + e;
    if(!req.empty())
      sendResult(req,errors.empty(),all);
    return;
    }
  if(type=="threat_control") {
    // the server's behavioral model decides threats to free npc's first (held from the scripts)
    if(doc.HasMember("hold"))
      observer.setHoldThreats(JsonRead::boolean(doc,"hold",false));
    if(doc.HasMember("deeds"))
      observer.setHoldDeeds(JsonRead::boolean(doc,"deeds",false));
    if(doc.HasMember("bandits"))
      observer.setHoldBandits(world,JsonRead::boolean(doc,"bandits",false));
    return;
    }

  if(world==nullptr) {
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

  if(type=="attach") {
    std::string err;
    const bool  ok = ctrl.attach(*world,JsonRead::str(doc,"npc"),err);
    sendResult(req,ok,err);
    }
  else if(type=="body_watch") {
    onBodyWatch(*world,doc);
    }
  else if(type=="body_acquire" || type=="body_goal" || type=="body_action" ||
          type=="body_heartbeat" || type=="body_release" || type=="body_disconnect" ||
          type=="body_control_status" || type=="body_events") {
    onBodyControl(*world,doc);
    }
  else if(type=="detach") {
    std::string err;
    const bool  ok = ctrl.detach(*world,JsonRead::str(doc,"npc"),"server",err);
    sendResult(req,ok,err);
    }
  else if(type=="action") {
    ctrl.action(*world,doc);
    }
  else if(type=="snapshot") {
    // any npc since v7: attached ones on the next tick, free ones at once
    if(!ctrl.requestSnapshot(*world,JsonRead::str(doc,"npc")))
      Log::e("[ai] snapshot of unknown npc: ",JsonRead::str(doc,"npc"));
    }
  else if(type=="story_spawn") {
    std::string err;
    const int   made = story.spawn(*world,doc,err);
    sendResult(req,made>0,err,std::to_string(made));
    }
  else if(type=="story_watch") {
    story.watch(doc);
    }
  else if(type=="story_nearby") {
    auto list = story.nearby(*world,doc);
    sendResult(req,!list.empty(),"no npc " + std::string(JsonRead::str(doc,"npc")),list);
    }
  else if(type=="story_state") {
    sendResult(req,true,"",story.state(*world,doc));
    }
  else if(type=="npc_chests") {
    // v28: the npc's chests and what lies in them
    if(Npc* npc = npcBySymbol(*world,JsonRead::str(doc,"npc")))
      sendResult(req,true,"",NpcChests::of(*world,*npc)); else
      sendResult(req,false,"no npc " + std::string(JsonRead::str(doc,"npc")));
    }
  else if(type=="story_people") {
    sendResult(req,true,"",story.people(*world));
    }
  else if(type=="story_tag") {
    const int found = story.tag(*world,doc);
    sendResult(req,true,"",std::to_string(found));
    }
  else if(type=="story_eval") {
    onStoryEval(*world,doc);
    }
  else if(type=="story_program") {
    // the program a dialog's function runs now (v23), or the scripts' own (`own`, v25), for the director to edit
    std::string err;
    auto json = graph.program(JsonRead::str(doc,"node"),JsonRead::str(doc,"part"),JsonRead::boolean(doc,"own",false),err);
    sendResult(req,!json.empty(),err,json);
    }
  else if(type=="story_npc") {
    // v34: a character of the director's, made once (docs/director.md, stage 2, layer 2)
    std::string err;
    auto        value = StoryCast::npc(*world,doc,err);
    sendResult(req,!value.empty(),err,value);
    }
  else if(type=="story_effect") {
    bool farFight = false;
    if(auto effects = doc.FindMember("effects"); effects!=doc.MemberEnd() && effects->value.IsArray())
      for(const auto& effect:effects->value.GetArray())
        farFight = farFight || JsonRead::str(effect,"do")=="knockout" || JsonRead::str(effect,"do")=="wound";
    if(auto npc = npcBySymbol(*world,JsonRead::str(doc,"npc"));
       !farFight && npc!=nullptr && BodyController::owns(*npc)) {
      BodyController::takeover(*npc,"story_takeover");
      if(BodyController::owns(*npc)) {
        sendResult(req,false,"body control is releasing at a safe boundary; retry story effect");
        return;
        }
      }
    std::string err, value;
    const bool  ok = story.effects(*world,doc,err,value);
    sendResult(req,ok,err,value);
    }
  else if(type=="raise_dead") {
    std::string err;
    const bool  ok = onRaiseDead(*world,doc,err);
    sendResult(req,ok,err);
    }
  else if(type=="npc_act") {
    observer.act(*world,doc);
    }
  else if(type=="npc_view") {
    auto it = doc.FindMember("npcs");
    if(it==doc.MemberEnd())
      sendResult(req,false,"no npcs"); else
      sendResult(req,true,"",view.views(*world,it->value));
    }
  else if(type=="routine") {
    observer.routine(*world,doc);
    }
  else if(type=="hold_verdict") {
    observer.verdict(*world,doc);
    }
  else if(type=="beast") {
    std::string err;
    const bool  ok = beasts.command(*world,doc,err);
    sendResult(req,ok,err);
    }
  else if(type=="say") {
    onSay(*world,doc);
    }
  else if(type=="chat_text") {
    // the reply as it is generated: shown right away, its lines voice it later
    ensureChat();
    const auto symbol = JsonRead::str(doc,"npc");
    const auto text   = std::string(JsonRead::str(doc,"text"));
    Npc*       npc    = npcBySymbol(*world,symbol);
    chat->upsertLine(JsonRead::str(doc,"reply"),
                     npc!=nullptr ? std::string(npc->displayName()) : std::string(symbol),
                     text,LineLibrary::durationFor(text));
    }
  else if(type=="ptt_audio") {
    playerVoice.audio(*world,doc,Application::tickCount());
    }
  else if(type=="say_audio" || type=="say_end") {
    onSayAudio(*world,doc);
    }
  else if(type=="say_face") {
    // the face of a line from its sound (v63): the voice of that line plays it, whichever comes first
    const auto line  = std::string(JsonRead::str(doc,"line"));
    Npc*       npc   = npcBySymbol(*world,JsonRead::str(doc,"npc"));
    auto       track = LineCues::readFace(doc);
    if(track!=nullptr && npc==nullptr)
      Log::e("[ai] say_face: no npc ",JsonRead::str(doc,"npc")," for ",line);
    else if(track!=nullptr) {
      npc->setFaceTrack(std::move(track),line);
      Log::i("[ai] face track ",JsonRead::str(doc,"npc")," ",line);
      }
    }
  else if(type=="chat_status") {
    onChatStatus(*world,doc);
    }
  else if(type=="feat_toast") {
    // a feat of the hero (v53): a quiet toast, nothing answers it
    ensureChat();
    chat->showFeat(std::string(JsonRead::str(doc,"title")),
                   std::string(JsonRead::str(doc,"text")),
                   std::string(JsonRead::str(doc,"icon")));
    refreshChronicle();  // a new feat or a shown epilogue: the diary's copy follows
    }
  else if(type=="transcript") {
    onTranscript(doc);
    }
  else if(type=="hush") {
    onHush(*world,doc);
    }
  else if(type=="deal_show") {
    onDealShow(*world,doc);
    }
  else if(type=="deal_hide") {
    if(chat!=nullptr)
      chat->hideDeal(JsonRead::str(doc,"deal"));
    }
  else {
    sendResult(req,false,"unknown message type: " + std::string(type));
    }
  }

void AiBridge::Impl::resetBodyObservations() {
  bodyResetPending = false;
  BodyObservations::reset(++bodyGeneration);
  }

void AiBridge::Impl::finishBodyReset(World* world) {
  if(!bodyResetPending)
    return;
  if(world!=nullptr) {
    for(uint32_t i=0;i<world->npcCount();++i) {
      auto npc = world->npcById(i);
      if(npc!=nullptr && BodyController::owns(*npc))
        return;
      }
    }
  resetBodyObservations();
  }

void AiBridge::Impl::pumpBodyControl() {
  // MainWindow does not tick the world while paused. The application timer still runs on the
  // same main thread, so pause and wall timeout invalidate pending commands without simulation.
  if(GameHost::inst().loadState()!=GameHost::LoadState::Idle)
    return;
  BodyController::pause(GameHost::inst().isPaused());
  BodyController::pumpWatchdogs();
  finishBodyReset(GameHost::inst().activeWorld());
  if(!GameHost::inst().isPaused())
    return;
  std::vector<Inbound> queue;
  {
    std::lock_guard<std::mutex> guard(sync);
    for(auto it=inbound.begin();it!=inbound.end();) {
      bool body = false;
      if(it->kind==Inbound::Message) {
        rapidjson::Document msg;
        msg.Parse(it->text.c_str(),it->text.size());
        body = !msg.HasParseError() && msg.IsObject() && JsonRead::str(msg,"type").starts_with("body_");
        }
      if(it->kind!=Inbound::Message || body) {
        queue.push_back(std::move(*it));
        it = inbound.erase(it);
        } else {
        ++it;
        }
      }
  }
  // Reply to body requests and close the transport during pause; legacy gameplay commands keep
  // their existing behavior of waiting for the next world tick.
  auto world = GameHost::inst().activeWorld();
  for(auto& in:queue)
    processInbound(world,in);
  }

void AiBridge::Impl::onBodyControl(World& world, const rapidjson::Value& msg) {
  BodyController::pause(GameHost::inst().isPaused());
  const auto req = JsonRead::str(msg,"req");
  if(req.empty())
    return;
  if(JsonRead::str(msg,"type")=="body_acquire") {
    if(JsonRead::str(msg,"mode")!="realtime") {
      sendResult(req,false,"ordinary game body control requires realtime mode");
      return;
      }
    auto id = msg.FindMember("entity_id");
    auto npc = id!=msg.MemberEnd() && id->value.IsUint64()
               ? BodyObservations::findEntity(id->value.GetUint64()) : nullptr;
    if(npc!=nullptr) {
      const auto symbol = npcSymbol(world,*npc);
      if(ctrl.isAttached(symbol) || observer.isActing(symbol) || npc->isTalk() ||
         GameHost::inst().isNpcInDialog(*npc)) {
        sendResult(req,false,"NPC already has conversation or soft-action body ownership");
        return;
        }
      }
    }
  // Exactly the same parser, scope checks, lease and resolver as the headless IPC adapter.
  send(JsonWriter("result").str("req",req).boolean("ok",true)
       .raw("value",BodyController::handleJson(msg,true)).finish());
  }

void AiBridge::Impl::onBodyWatch(World& world, const rapidjson::Value& msg) {
  const auto req = JsonRead::str(msg,"req");
  auto npcs = msg.FindMember("npcs");
  auto rate = msg.FindMember("rate_hz");
  if(req.empty() || npcs==msg.MemberEnd() || !npcs->value.IsArray() || npcs->value.Size()>4 ||
     (rate!=msg.MemberEnd() && (!rate->value.IsInt() ||
                              (rate->value.GetInt()!=10 && rate->value.GetInt()!=20)))) {
    sendResult(req,false,"body_watch needs req, up to 4 npc symbols and rate_hz 10 or 20");
    return;
    }
  std::vector<Npc*> watched;
  for(const auto& name:npcs->value.GetArray()) {
    if(!name.IsString() || name.GetStringLength()==0 || name.GetStringLength()>128) {
      sendResult(req,false,"invalid body_watch npc symbol");
      return;
      }
    const auto symbol = AiNpc::upper(std::string_view(name.GetString(),name.GetStringLength()));
    Npc* npc = nullptr;
    if(symbol=="PLAYER" || symbol=="HERO") {
      npc = world.player();
      }
    else {
      if(const auto instance = AiNpc::npcInstanceId(world,symbol)) {
        npc = world.findNpcByInstance(*instance);
        // Script symbols identify types; refuse copies instead of silently watching the first.
        if(world.findNpcByInstance(*instance,1)!=nullptr) {
          sendResult(req,false,"ambiguous body_watch npc symbol: "+symbol);
          return;
          }
        }
      }
    if(npc==nullptr || std::find(watched.begin(),watched.end(),npc)!=watched.end()) {
      sendResult(req,false,npc==nullptr ? "unknown body_watch npc: "+symbol :
                                         "duplicate body_watch npc: "+symbol);
      return;
      }
    watched.push_back(npc);
    }
  const uint64_t periodMs = (rate==msg.MemberEnd() || rate->value.GetInt()==20) ? 50 : 100;
  if(BodyController::hasOwners()) {
    const auto reason = BodyController::updateWatch(watched,periodMs);
    if(std::string_view(reason)!="allowed") {
      sendResult(req,false,reason);
      return;
      }
    } else {
    resetBodyObservations();
    if(!watched.empty()) {
      BodyObservations::Config config;
      config.periodMs = periodMs;
      config.maxActors = 4;
      config.queueCapacity = 16;
      BodyObservations::configure(config);
      BodyObservations::watch(watched);
      }
    BodyController::setActors(watched);
    }
  BodyController::pause(GameHost::inst().isPaused());
  // Observation alone does not attach a controller, clear AI queues or claim body ownership.
  sendResult(req,true,"",BodyObservations::statsJson());
  }

void AiBridge::Impl::send(std::string&& text) {
  if(!connected)
    return;
  ws.sendText(text);
  }

std::string AiBridge::Impl::storyLine(const std::string& npc, const std::string& text) {
  auto id = "AIB_G" + std::to_string(++graphLines);
  lines.add(id,npc,text);
  askVoice(id,npc,text);
  return id;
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
  const auto symbol = upperSymbol(JsonRead::str(msg,"npc"));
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
  auto spell = upperSymbol(JsonRead::str(msg,"spell"));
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
  std::string out = "[";
  for(auto& e : it->value.GetArray()) {
    std::string value, err;
    if(!graph.evaluate(world,npc,e,value,err))
      value = "null";
    out += (out.size()>1 ? "," : "") + value;
    }
  sendResult(req,true,"",out + "]");
  }

void AiBridge::Impl::sendWorld(std::string_view type, World* world) {
  if(world==nullptr)
    return;
  send(JsonWriter(type).str("world",world->name()).finish());
  }

bool AiBridge::Impl::onConsoleCommand(std::string_view cmd, std::string& reply) {
  auto args = split(cmd);
  if(args.empty() || lower(args[0])!="ai")
    return false;

  World*     world = GameHost::inst().activeWorld();
  const auto sub   = args.size()>1 ? lower(args[1]) : std::string("status");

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

  if(sub=="necro" && args.size()>2) {
    // ai necro <npc> [spell] [picture]: the necromancer's answer without the server (docs/xardas-wrath.md)
    Npc* npc = npcBySymbol(*world,upperSymbol(args[2]));
    if(npc==nullptr) {
      reply = "no npc " + args[2];
      return true;
      }
    Necromancy::Card card;
    card.image = args.size()>4 ? args[4] : "";
    card.title = "Конец";
    const auto spell = args.size()>3 ? upperSymbol(args[3]) : std::string("SPL_SKULL");
    reply = necro.start(*world,*npc,std::move(card),spell,err) ? "necro " + spell : err;
    return true;
    }
  if(sub=="fate" && args.size()>2) {
    // ai fate death|wrath|finale: the final card as that ending asks for it (docs/achievements.md)
    fate.finish(*world,lower(args[2]),false);
    reply = "fate " + fate.status();
    return true;
    }
  if(sub=="beast" && args.size()>2) {
    // ai beast listen|calm|sit|flee|attack|resume [ms]: the word on the wolf nearest the hero (docs/beasts.md),
    // without the server; sit is calm sitting down
    const auto what = lower(args[2]);
    const auto ms   = args.size()>3 ? int64_t(std::atoll(args[3].c_str())) : int64_t(0);
    reply = beasts.console(*world,what=="sit" ? "calm" : what,ms,what=="sit");
    return true;
    }
  if(sub=="ptt" && args.size()>2) {
    // the T key without a keyboard (the test bench): ai ptt start [<wav> said for the hero] | stop | cancel
    const auto state = lower(args[2]);
    if(state!="start" && state!="stop" && state!="cancel") {
      reply = "usage: ai ptt start [<wav>] | stop | cancel";
      return true;
      }
    std::string audio;
    if(state=="start" && args.size()>3) {
      // the rest of the line: a path may have spaces
      const auto at = cmd.find(args[3]);
      audio = std::string(cmd.substr(at));
      }
    sendPtt(state=="start" ? "ptt_start" : (state=="stop" ? "ptt_stop" : "ptt_cancel"),audio);
    reply = connected ? "ptt " + state : "ptt " + state + " (server is not connected!)";
    return true;
    }

  if(sub=="dialogs" && args.size()>2) {
    auto symbol = args[2];
    for(auto& c : symbol)
      c = GothicText::asciiUpper(c);
    Npc* npc = npcBySymbol(*world,symbol);
    if(npc==nullptr) {
      reply = "no npc " + args[2];
      return true;
      }
    reply = args[2] + " offers:";
    for(auto& id : graph.offered(*world,*npc))
      reply += " " + id;
    return true;
    }
  if(sub=="skip" && args.size()>2) {
    // its important dialogs count as told, as `debug skip_important` does: a shot's npc does not stop the hero
    Npc* npc = npcBySymbol(*world,upperSymbol(args[2]));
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
    Npc* npc = lower(args[2])=="player" ? world->player() : npcBySymbol(*world,upperSymbol(args[2]));
    const auto side = args.size()>4 ? upperSymbol(args[4]) : std::string();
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
    Npc* npc = lower(args[2])=="player" ? world->player() : npcBySymbol(*world,upperSymbol(args[2]));
    const auto half = lower(args[4]);
    if(npc==nullptr || (half!="upper" && half!="lower")) {
      reply = npc==nullptr ? "no npc " + args[2] : "the half is upper or lower";
      return true;
      }
    reply = npc->startLeak(lower(args[3]),half=="lower")
              ? "leak " + lower(args[3]) + " " + half
              : "no leak " + args[3] + " " + half + " on its head (an own head with leaks in its face profile)";
    return true;
    }

  reply = "usage: ai status | ai attach <npc> | ai detach [npc] | ai dialogs <npc> | ai skip <npc> | ai ptt start [<wav>]|stop|cancel"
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

void AiBridge::Impl::askVoice(const std::string& line, const std::string& npc, const std::string& text) {
  World* world = GameHost::inst().activeWorld();
  Npc*   who   = world!=nullptr ? npcBySymbol(*world,npc) : nullptr;
  if(who==nullptr || who->isPlayer())
    return;  // the hero's lines of the director's stay subtitles: his voice is the game's own
  if(voicing.size()>256)
    voicing.clear();  // asked long ago and never answered: no voice service
  voicing.insert(line);
  send(JsonWriter("line_voice")
         .str("npc",npc)
         .str("name",who->displayName())
         .str("line",line)
         .str("text",text)
         .finish());
  }

void AiBridge::Impl::voiceStoryLine(World& world, const rapidjson::Value& msg, const std::string& id) {
  // the voice comes to the line that is there: queued, or already started without one
  auto* l = lines.find(id);
  if(l==nullptr || l->voice!=nullptr || !JsonRead::boolean(msg,"stream",false))
    return;
  if(l->started && lastLine[l->npc]!=id)
    return;  // too late: the npc has moved on to its next line
  l->voice = std::make_shared<VoiceBuffer>(uint32_t(JsonRead::integer(msg,"rate",24000)));
  if(!l->started)
    return;  // it starts with its voice
  // it started as a subtitle: the voice starts now, and the npc waits for it (shortened once it is all in)
  startVoice(*l);
  if(Npc* npc = npcBySymbol(world,l->npc))
    npc->setAiOutputBarrier(LineLibrary::streamedTime(*l),false);
  }

void AiBridge::Impl::onSay(World& world, const rapidjson::Value& msg) {
  const auto symbol = std::string(JsonRead::str(msg,"npc"));
  const auto line   = std::string(JsonRead::str(msg,"line"));
  if(voicing.erase(line)>0) {
    voiceStoryLine(world,msg,line);
    return;
    }
  Npc*       pl     = world.player();
  Npc*       npc    = ctrl.find(world,symbol);
  if(npc==nullptr) {
    // a free npc (v6) may speak too, unless it is in a dialog or out of action
    npc = npcBySymbol(world,symbol);
    if(npc!=nullptr && (npc->isPlayer() || npc->isDead() || npc->isDown() || npc->isTalk() ||
                        GameHost::inst().isNpcInDialog(*npc)))
      npc = nullptr;
    }
  if(npc==nullptr || pl==nullptr) {
    Log::e("[ai] say: npc cannot speak now: ",symbol," ",line);
    return;
    }
  // whom it is said to (v15): another npc, or the hero
  const auto toSym = std::string(JsonRead::str(msg,"to"));
  Npc*       to    = pl;
  if(!toSym.empty() && toSym!="PLAYER") {
    to = npcBySymbol(world,toSym);
    if(to==nullptr || to==npc || to->isDead() || to->isDown() || GameHost::inst().isNpcInDialog(*to)) {
      Log::e("[ai] say: no one to say it to: ",symbol," -> ",toSym," ",line);
      return;
      }
    }
  const std::string toId = to!=pl ? npcSymbol(world,*to) : std::string();
  if(BodyController::owns(*npc) &&
     (!LineLibrary::isExternal(line) || !JsonRead::boolean(msg,"overlay",false))) {
    BodyController::legacyRejected(*npc,"legacy_queued_speech_rejected");
    Log::i("[ai] say: body provider owns queued speech/turns: ",symbol," ",line);
    return;
    }
  if(!LineLibrary::isExternal(line)) {
    // an original line of the game (v8): subtitle and voice come from the game's own files
    auto* sh = world.rules().storyHost();
    const auto key = sh!=nullptr ? sh->originalMessageName(storygraph::resourceName(line)) : std::string_view();
    if(key.empty()) {
      Log::e("[ai] say: no such line: ",line);
      return;
      }
    originalLines[std::string(key)] = {symbol,toId,line};
    if(to!=pl)
      npc->aiPush(AiQueue::aiTurnToNpc(to));  // the body turns to the one it speaks to
    npc->aiPush(AiQueue::aiOutput(*to,key,0));
    return;
    }
  auto wav   = fromBase64(JsonRead::str(msg,"audio"));
  auto voice = std::shared_ptr<VoiceBuffer>();
  if(JsonRead::boolean(msg,"stream",false))
    voice = std::make_shared<VoiceBuffer>(uint32_t(JsonRead::integer(msg,"rate",24000)));
  lines.add(line,symbol,std::string(JsonRead::str(msg,"text")),std::move(wav),std::move(voice),
            std::string(JsonRead::str(msg,"reply")));
  lines.find(line)->mood   = std::string(JsonRead::str(msg,"mood"));
  // its gestures and leak (v61)
  lines.find(line)->cues   = LineCues::read(msg,symbol,line,lines.find(line)->text,JsonRead::boolean(msg,"stream",false));
  lines.find(line)->filler = JsonRead::boolean(msg,"filler",false);
  lines.find(line)->to     = toId;
  if(!JsonRead::boolean(msg,"overlay",false)) {
    // to an npc it turns first: the line makes the two look at each other, but never turns the body
    if(to!=pl)
      npc->aiPush(AiQueue::aiTurnToNpc(to));
    npc->aiPush(AiQueue::aiOutput(*to,line,0));
    return;
    }
  // on the move (v6): not queued, so the npc keeps doing what it does (running, fighting)
  auto* l = lines.find(line);
  l->overlay = true;
  std::string_view text;
  uint32_t         time = 0;
  lines.lookup(line,text,time);  // starts it: voice stream, subtitle, line_started
  if(!l->wav.empty()) {
    uint64_t len = 0;
    std::shared_ptr<LipSync::Track> lips;
    world.addDlgSound(line + ".WAV",npc->mapHeadBone(),WorldSound::talkRange,len,&lips);
    npc->startSpeech(std::move(lips));
    }
  npc->startFaceAnim("VISEME",1,time);
  // it looks at the one it speaks to while it speaks, and that one at it (a line in the queue does that
  // itself); on the move the body does not turn
  npc->setTalkPartner(to,time+1000);
  to->setTalkPartner(npc,time+1000);
  }

void AiBridge::Impl::onSayAudio(World& world, const rapidjson::Value& msg) {
  auto* line = lines.find(JsonRead::str(msg,"line"));
  // the time of the words may come with any piece of the voice, or at its end (v62)
  if(line!=nullptr && line->cues!=nullptr)
    LineCues::readWords(msg,*line->cues);
  if(line==nullptr || line->voice==nullptr)
    return;
  if(JsonRead::str(msg,"type")=="say_audio") {
    const auto pcm = fromBase64(JsonRead::str(msg,"data"));
    line->voice->append(pcm.data(),pcm.size());
    return;
    }
  line->voice->finish();
  for(auto& v:voices)
    if(v.line==line->id)
      correctBarrier(world,v);
  }

void AiBridge::Impl::startVoice(const LineLibrary::Line& line) {
  auto&  host  = GameHost::inst();
  World* world = host.activeWorld();
  Npc*   npc   = world!=nullptr ? npcBySymbol(*world,line.npc) : nullptr;
  if(npc==nullptr || !host.hasSession())
    return;
  Voice v;
  v.line      = line.id;
  v.npc       = line.npc;
  v.buf       = line.voice;
  v.startedAt = world->tickCount();
  v.sized     = line.voice->isFinished() || line.overlay;  // nothing to correct then
  v.overlay   = line.overlay;
  v.effect    = host.loadSessionSound(VoiceBuffer::producer(line.voice));
  if(!v.effect.isEmpty()) {
    v.effect.setPosition(npc->mapHeadBone());
    v.effect.setMaxDistance(WorldSound::talkRange);
    v.effect.setVolume(Bench::voiceStems() ? 0.f : 2.f);  // as WorldSound does for dialog speech
    if(Bench::voiceStems())
      line.voice->record(Bench::aiVoiceStem(line.npc,line.id,line.voice->rate()));
    v.effect.play();
    line.voice->lipTrack()->setName(line.id);  // the seed of the brows on its accents
    npc->startSpeech(line.voice->lipTrack());  // the mouth follows what the audio thread plays
    }
  Log::i("[ai] voice ",line.id," starts with ",line.voice->durationMs()," ms of audio",
         line.voice->isFinished() ? " (complete)" : " (streaming)");
  voices.push_back(std::move(v));
  }

void AiBridge::Impl::correctBarrier(World& world, Voice& v) {
  if(v.sized)
    return;
  v.sized = true;
  Npc* npc = npcBySymbol(world,v.npc);
  if(npc==nullptr || lastLine[v.npc]!=v.line)
    return;  // the npc has moved on
  const uint64_t end = v.startedAt + v.buf->durationMs() + LineLibrary::VoicePauseMs;
  const uint64_t now = world.tickCount();
  npc->setAiOutputBarrier(end>now ? end-now : 0, false);
  }

void AiBridge::Impl::tickVoices(World& world) {
  const uint64_t now = Application::tickCount();
  for(auto& v:voices) {
    if(v.buf->isFinished() && !v.sized)
      correctBarrier(world,v);
    if(!v.effect.isEmpty())
      if(auto npc = npcBySymbol(world,v.npc))
        v.effect.setPosition(npc->mapHeadBone());
    if(v.drainedAt==0 && v.buf->isDrained()) {
      v.drainedAt = now;
      Log::i("[ai] voice ",v.line," played, ",v.buf->durationMs()," ms");
      Bench::aiVoiceEnd(v.npc,v.buf->durationMs());
      }
    }
  // keep the source a little after the last sample: OpenAL still holds a buffer of it
  voices.erase(std::remove_if(voices.begin(),voices.end(),[now](const Voice& v) {
    return v.drainedAt!=0 && now>v.drainedAt+500;
    }),voices.end());
  }

void AiBridge::Impl::onChatStatus(World& world, const rapidjson::Value& msg) {
  const auto status = JsonRead::str(msg,"status");
  // the npc thinks of its answer until it starts (the eyes aside, tickListener)
  if(status=="thinking") {
    if(!thinker.empty() && thinker!=JsonRead::str(msg,"npc"))
      if(Npc* old = npcBySymbol(world,thinker))
        old->thinkOfAnswer(0);
    thinker    = std::string(JsonRead::str(msg,"npc"));
    thinkUntil = world.tickCount() + ThinkMax;
    Log::i("[ai] ",thinker," thinks of an answer");
    if(listener==thinker)
      listenUntil = 0;  // it heard him out
    }
  else if(status=="idle")
    thinkUntil = std::min(thinkUntil, world.tickCount() + ThinkVoice);
  else if(status=="error")
    thinkUntil = 0;

  if(chat==nullptr)
    return;
  if(status=="thinking") {
    Npc* npc = npcBySymbol(world,JsonRead::str(msg,"npc"));
    if(npc!=nullptr)
      chat->setStatus(std::string(npc->displayName()) + " думает...");
    }
  else if(status=="recognizing")
    chat->setStatus("Распознаю речь...");
  else if(status=="notice" || status=="error") {
    chat->setPartial("");
    const auto detail = std::string(JsonRead::str(msg,"detail"));
    chat->setStatus(status=="error" ? "Ошибка: " + detail : detail);
    }
  else
    chat->setStatus("");
  }

void AiBridge::Impl::onTranscript(const rapidjson::Value& msg) {
  // what the player says: partial while he speaks, the final one as his line, to whom the server decided
  ensureChat();
  const auto text = std::string(JsonRead::str(msg,"text"));
  if(!JsonRead::boolean(msg,"final",true)) {
    chat->setPartial(text);
    // his words came: the one listening may nod
    if(World* world = GameHost::inst().activeWorld(); world!=nullptr && !listener.empty())
      if(Npc* npc = npcBySymbol(*world,listener))
        npc->heardWords();
    return;
    }
  if(const auto to = JsonRead::str(msg,"to"); !to.empty())
    lastAddressee = std::string(to);
  chat->setPartial("");
  chat->setStatus("");
  if(text.empty())
    return;
  std::string who = "Ты";
  const auto  to  = JsonRead::str(msg,"to_name");
  Bench::aiHeard(JsonRead::str(msg,"text"),to);
  if(!to.empty())
    who.append(" -> ").append(to);
  const auto time = LineLibrary::durationFor(text);
  chat->addLine(std::move(who),text,time);

  // the hero and the one he speaks to look at each other
  World* world = GameHost::inst().activeWorld();
  Npc*   pl    = world!=nullptr ? world->player() : nullptr;
  Npc*   npc   = world!=nullptr ? npcBySymbol(*world,std::string(JsonRead::str(msg,"to"))) : nullptr;
  if(pl!=nullptr && npc!=nullptr && npc!=pl) {
    pl->setTalkPartner(npc,time+1000);
    npc->setTalkPartner(pl,time+1000);
    }
  }

void AiBridge::Impl::onHush(World& world, const rapidjson::Value& msg) {
  const auto symbol = std::string(JsonRead::str(msg,"npc"));
  lines.hush(symbol);
  // the voice stops with its source
  voices.erase(std::remove_if(voices.begin(),voices.end(),[&](const Voice& v) { return v.npc==symbol; }),
               voices.end());
  if(Npc* npc = npcBySymbol(world,symbol)) {
    npc->setAiOutputBarrier(0,false);  // the line it was saying is over: its queue goes on
    npc->stopDlgAnim();                // gestures and lips
    }
  const auto reply  = JsonRead::str(msg,"reply");
  const auto lineId = JsonRead::str(msg,"line");
  if(chat!=nullptr) {
    // the subtitle keeps what was said: of a reply, or of a line said on its own (v15)
    if(!reply.empty())
      chat->cut(reply,std::string(JsonRead::str(msg,"said"))); else
    if(!lineId.empty())
      chat->cut(lineId,std::string(JsonRead::str(msg,"said")));
    }
  // the npc it was said to listens no more
  if(auto* l = lineId.empty() ? nullptr : lines.find(lineId); l!=nullptr && !l->to.empty())
    if(Npc* to = npcBySymbol(world,l->to))
      to->stopListening();
  }

void AiBridge::Impl::ensureChat() {
  if(chat!=nullptr)
    return;
  chat = std::make_unique<ChatOverlay>();
  chat->canSpeak    = [this]() { return canSpeak(); };
  chat->onSubmit    = [this](const std::string& text) { submitChat(text); };
  chat->onPttStart  = [this]() { sendPtt("ptt_start"); };
  chat->onPttStop   = [this]() {
    sendPtt("ptt_stop");
    chat->setStatus("Распознаю речь...");
    };
  chat->onPttCancel = [this]() { sendPtt("ptt_cancel"); };
  chat->canDeal     = [this]() {
    auto&  host  = GameHost::inst();
    World* world = host.activeWorld();
    return connected && world!=nullptr && world->player()!=nullptr && !host.isPaused();
    };
  chat->onDealAccept = [this](const std::string& deal, int32_t version) {
    send(JsonWriter("deal_accept").str("deal",deal).integer("version",version).finish());
    };
  chat->onDealDecline = [this](const std::string& deal, int32_t version) {
    send(JsonWriter("deal_decline").str("deal",deal).integer("version",version).finish());
    };
  SystemApi::addOverlay(chat.get());
  }

void AiBridge::Impl::onDealShow(World& world, const rapidjson::Value& msg) {
  ensureChat();
  auto lines = [](const rapidjson::Value& m, const char* key) {
    std::vector<ChatOverlay::DealLine> out;
    if(auto it = m.FindMember(key); it!=m.MemberEnd() && it->value.IsArray())
      for(auto& x : it->value.GetArray()) {
        ChatOverlay::DealLine l;
        l.item  = std::string(JsonRead::str(x,"item"));
        l.count = int32_t(JsonRead::integer(x,"count",1));
        l.text  = JsonRead::str(x,"text");
        out.push_back(std::move(l));
        }
    return out;
    };
  const auto symbol = JsonRead::str(msg,"npc");
  Npc*       npc    = npcBySymbol(world,symbol);
  chat->showDeal(std::string(JsonRead::str(msg,"deal")),int32_t(JsonRead::integer(msg,"version",1)),
                 npc!=nullptr ? std::string(npc->displayName()) : std::string(symbol),
                 lines(msg,"npc_gives"),lines(msg,"hero_gives"));
  tickDeal(world);
  }

void AiBridge::Impl::tickDeal(World& world) {
  // what the hero lacks of what he gives: the window marks it and Y waits
  Npc* pl = world.player();
  if(chat==nullptr || chat->shownDeal().id.empty() || pl==nullptr)
    return;
  chat->markMissing([&](const ChatOverlay::DealLine& l) {
    if(l.item.empty())
      return false;  // not a thing given now: a lie forgiven, a debt to pay later
    const auto id = AiNpc::findItemInstance(world,l.item);
    return !id || pl->itemCount(*id) < size_t(std::max(0,l.count));
    });
  }

std::string AiBridge::Impl::dealJson() {
  if(chat==nullptr || chat->shownDeal().id.empty())
    return "null";
  auto&      d = chat->shownDeal();
  JsonWriter j("deal_window");
  j.str("deal",d.id).integer("version",d.version).str("npc",d.npc);
  j.array("missing");
  for(auto& l:d.heroGives)
    if(l.missing)
      j.item(l.item);
  j.endArray();
  j.array("npc_gives");
  for(auto& l:d.npcGives)
    j.item(l.text);
  j.endArray();
  j.array("hero_gives");
  for(auto& l:d.heroGives)
    j.item(l.text);
  j.endArray();
  j.boolean("sent",d.sent);
  return j.finish();
  }

bool AiBridge::Impl::canSpeak() {
  auto&  host  = GameHost::inst();
  World* world = host.activeWorld();
  Npc*   pl    = world!=nullptr ? world->player() : nullptr;
  if(pl==nullptr || host.isPaused() || host.isInDialog() || pl->isDown())
    return false;
  if(!connected) {
    host.onPrint("ИИ-сервер не подключён");
    return false;
    }
  return true;
  }

std::string AiBridge::Impl::focusSymbol(World& world) {
  Npc* pl  = world.player();
  Npc* npc = pl!=nullptr ? pl->target() : nullptr;
  if(npc==nullptr || npc->isPlayer() || npc->isDead())
    return {};
  return npcSymbol(world,*npc);
  }

void AiBridge::Impl::submitChat(const std::string& text) {
  World* world = GameHost::inst().activeWorld();
  if(world==nullptr || world->player()==nullptr || text.empty())
    return;
  // shown once the server has decided whom it is said to (transcript)
  JsonWriter j("player_text");
  j.str("text",text);
  if(auto focus = focusSymbol(*world); !focus.empty())
    j.str("focus",focus);
  send(j.finish());
  }

Npc* AiBridge::Impl::pickListener(World& world) {
  Npc* pl = world.player();
  if(pl==nullptr)
    return nullptr;
  auto near = [&](Npc* n) {
    return n!=nullptr && n!=pl && !n->isDown() && n->isHuman() && (n->position()-pl->position()).length()<=ListenRange;
    };
  // the one he looks at, the one he spoke to last, else the nearest in front of him
  if(Npc* f = pl->target(); near(f))
    return f;
  if(Npc* n = lastAddressee.empty() ? nullptr : npcBySymbol(world,lastAddressee); near(n))
    return n;
  const float a    = pl->rotationRad();
  const Vec3  dir  = {std::cos(a), 0, std::sin(a)};
  Npc*        best = nullptr;
  float       dist = ListenRange;
  world.detectNpc(pl->position(),ListenRange,[&](Npc& n) {
    if(!near(&n))
      return;
    Vec3        d = n.position()-pl->position();
    const float l = std::sqrt(d.x*d.x + d.z*d.z);
    if(l<1.f || (d.x*dir.x + d.z*dir.z)/l<ListenFront || l>=dist)
      return;
    best = &n;
    dist = l;
    });
  return best;
  }

void AiBridge::Impl::tickListener(World& world) {
  const uint64_t now = world.tickCount();
  Npc*           pl  = world.player();
  if(!listener.empty()) {
    Npc* npc = npcBySymbol(world,listener);
    if(npc!=nullptr && pl!=nullptr && (pttHeld || (now<listenUntil && listenUntil<=now+ListenAfter))) {
      npc->listenTo(500,pl);
      // the two look at each other while he speaks
      npc->setTalkPartner(pl,1000);
      pl->setTalkPartner(npc,1000);
      } else {
      if(npc!=nullptr)
        npc->stopListening();
      listener.clear();
      }
    }
  if(!thinker.empty()) {
    Npc* npc = npcBySymbol(world,thinker);
    if(npc!=nullptr && pl!=nullptr && now<thinkUntil && thinkUntil<=now+ThinkMax) {
      npc->thinkOfAnswer(500);
      npc->setTalkPartner(pl,1000);  // the eyes go aside from him, he stays the one it talks to
      } else {
      if(npc!=nullptr)
        npc->thinkOfAnswer(0);
      thinker.clear();
      }
    }
  }

void AiBridge::Impl::tickAddressed(World& world) {
  const uint64_t now = world.tickCount();
  for(auto it=addressed.begin(); it!=addressed.end();) {
    auto& a   = it->second;
    Npc*  npc = npcBySymbol(world,it->first);
    Npc*  to  = npcBySymbol(world,a.to);
    if(npc==nullptr || to==nullptr || to->isDown() || now>=a.until) {
      it = addressed.erase(it);
      continue;
      }
    // the accents its voice has reached so far: a word of it came for each
    for(const int32_t n = npc->voiceAccents(a.line,*to); a.heard<n; ++a.heard) {
      to->heardWords();
      Log::i("[ai] ",a.to," hears accent ",a.heard+1," of ",a.line," (",it->first,")");
      }
    ++it;
    }
  }

void AiBridge::Impl::sendPtt(std::string_view type, std::string_view audio) {
  if(type=="ptt_start")
    playerVoice.begin(Application::tickCount()); else
    playerVoice.finish();
  JsonWriter j(type);
  if(World* world = GameHost::inst().activeWorld())
    if(auto focus = focusSymbol(*world); !focus.empty())
      j.str("focus",focus);
  if(!audio.empty())
    j.str("audio",audio);
  send(j.finish());

  World* world = GameHost::inst().activeWorld();
  if(world==nullptr)
    return;
  if(type=="ptt_start") {
    pttHeld = true;
    Npc* npc = pickListener(*world);
    if(npc!=nullptr && npcSymbol(*world,*npc)!=listener) {
      if(Npc* old = listener.empty() ? nullptr : npcBySymbol(*world,listener))
        old->stopListening();
      listener = npcSymbol(*world,*npc);
      Log::i("[ai] ",listener," listens to the hero");
      }
    }
  else if(type=="ptt_stop") {
    pttHeld     = false;
    listenUntil = world->tickCount() + ListenAfter;
    }
  else {
    pttHeld     = false;
    listenUntil = 0;
    }
  }

void AiBridge::Impl::onLineStarted(const LineLibrary::Line& line) {
  const bool voiced = !line.wav.empty() || line.voice!=nullptr;
  if(line.npc==thinker && !line.filler)
    thinkUntil = 0;  // it answers: the eyes come back (tickListener); "Хм..." is said thinking
  send(JsonWriter("line_started").str("npc",line.npc).str("line",line.id).boolean("voiced",voiced).finish());
  lastLine[line.npc] = line.id;
  if(line.voice!=nullptr)
    startVoice(line);
  World*      world = GameHost::inst().activeWorld();
  Npc*        npc   = world!=nullptr ? npcBySymbol(*world,line.npc) : nullptr;
  Npc*        to    = world!=nullptr && !line.to.empty() ? npcBySymbol(*world,line.to) : nullptr;
  std::string name  = npc!=nullptr ? std::string(npc->displayName()) : line.npc;
  Bench::aiLine(line.npc,name,line.text,line.time,line.to,line.filler);
  // the face while the line is said, and a moment after (v8); the hands go with the mood too
  if(npc!=nullptr) {
    npc->setTalkMood(line.mood,line.id,line.time+MoodHoldMs);
    if(auto face = moodFace(line.mood); !face.empty()) {
      npc->startFaceAnim(face,1,line.time+MoodHoldMs);
      Log::i("[ai] face ",line.npc," ",face," for ",line.time+MoodHoldMs," ms");
      }
    if(line.cues!=nullptr) {
      line.cues->silentMs = line.time;
      npc->startCues(line.cues,voiced);
      std::string list;
      for(auto& c:line.cues->cues)
        list += " " + c.name + "@" + std::to_string(c.word) + c.side;
      if(const auto& l = line.cues->leak)
        list += " leak:" + l->felt + (l->lower ? ":lower@" : ":upper@") + std::to_string(l->word) +
                (line.cues->posed() ? " posed" : "");
      Log::i("[ai] cues ",line.npc," ",line.id,":",list);
      }
    }
  if(to!=nullptr) {
    // said to an npc (v15): it listens, as the hero's addressee does (not one that fell since the say: its
    // head would nod on the ground)
    if(!to->isDown()) {
      to->listenTo(line.time,npc);
      // and nods on the accents of its voice (tickAddressed)
      if(npc!=nullptr && voiced)
        addressed[line.npc] = Addressed{line.to,line.id,world->tickCount()+line.time+AddressedTail,0};
      }
    // two free ones standing in ZS_SMALLTALK would chatter into the line: their loop waits anew
    const ScriptFn smalltalk = AiNpc::scriptState(*world,"ZS_SMALLTALK");
    for(Npc* n:{npc,to})
      if(n!=nullptr && smalltalk.isValid() && n->isInState(smalltalk))
        n->setStateTime(0);
    name += " -> " + std::string(to->displayName());
    }
  ensureChat();
  if(!line.reply.empty()) {
    chat->extend(line.reply,line.time);  // its text is on screen already
    return;
    }
  // keyed by the line: a hush cuts it (v15)
  chat->upsertLine(line.id,std::move(name),line.text,line.time);
  }

void AiBridge::Impl::onOriginalLine(std::string_view id) {
  auto it = originalLines.find(std::string(id));
  if(it==originalLines.end())
    return;
  const auto pending = std::move(it->second);
  originalLines.erase(it);
  send(JsonWriter("line_started").str("npc",pending.npc).str("line",pending.wireId).boolean("voiced",true).finish());
  lastLine[pending.npc] = pending.wireId;
  std::string name = pending.npc;
  if(auto world = GameHost::inst().activeWorld())
    if(auto n = npcBySymbol(*world,pending.npc))
      name = std::string(n->displayName());
  // said to an npc (v15)
  if(!pending.to.empty())
    if(auto world = GameHost::inst().activeWorld())
      if(auto n = npcBySymbol(*world,pending.to))
        name += " -> " + std::string(n->displayName());
  const auto text = std::string(GameHost::inst().messageByName(id));
  ensureChat();
  chat->addLine(std::move(name),text,LineLibrary::durationFor(text));
  }

