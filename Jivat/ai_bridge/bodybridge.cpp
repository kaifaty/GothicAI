#include "bodybridge.h"

#include <algorithm>
#include <vector>

#include "game/bodycontroller.h"
#include "game/bodyobservations.h"
#include "game/gamehost.h"
#include "jsonread.h"
#include "jsonwriter.h"
#include "npcfind.h"
#include "world/objects/npc.h"
#include "world/world.h"

namespace {
constexpr size_t MaxBodyBufferedBytes = 65536;
}

void BodyBridge::resetObservations() {
  resetPending = false;
  BodyObservations::reset(++generation);
  }

void BodyBridge::finishReset(World* world) {
  if(!resetPending)
    return;
  if(world!=nullptr) {
    for(uint32_t i = 0; i < world->npcCount(); ++i) {
      auto* npc = world->npcById(i);
      if(npc!=nullptr && BodyController::owns(*npc))
        return;
      }
    }
  resetObservations();
  }

void BodyBridge::onReconnect(World* world) {
  // Reconnection invalidates old requests immediately, while an old owner's current locked
  // animation reaches its safe boundary before observation IDs are reset.
  BodyController::disconnect("");
  resetPending = true;
  finishReset(world);
  BodyController::pause(GameHost::inst().isPaused());
  }

void BodyBridge::onDisconnect() {
  BodyController::disconnect("");
  }

void BodyBridge::onStartLoading(bool connected, const SendFn& send) {
  // Deliver cancellation with the old identity before reset invalidates and clears its
  // bounded event stream. The loading notification follows it on the same transport.
  BodyController::cancelPending("loading");
  if(connected)
    send(BodyController::drainJson());
  resetObservations();
  }

void BodyBridge::onControl(World& world, const rapidjson::Value& msg, const BusyFn& isConversationBusy,
                           const SendFn& send, const ResultFn& sendResult) {
  BodyController::pause(GameHost::inst().isPaused());
  const auto req = JsonRead::str(msg,"req");
  if(req.empty())
    return;
  if(JsonRead::str(msg,"type")=="body_acquire") {
    if(JsonRead::str(msg,"mode")!="realtime") {
      sendResult(req,false,"ordinary game body control requires realtime mode",{});
      return;
      }
    auto id  = msg.FindMember("entity_id");
    auto npc = id!=msg.MemberEnd() && id->value.IsUint64()
               ? BodyObservations::findEntity(id->value.GetUint64()) : nullptr;
    if(npc!=nullptr) {
      const auto symbol = AiNpc::npcSymbol(world,*npc);
      if((isConversationBusy && isConversationBusy(*npc,symbol)) || npc->isTalk() ||
         GameHost::inst().isNpcInDialog(*npc)) {
        sendResult(req,false,"NPC already has conversation or soft-action body ownership",{});
        return;
        }
      }
    }
  // Exactly the same parser, scope checks, lease and resolver as the headless IPC adapter.
  send(JsonWriter("result").str("req",req).boolean("ok",true)
       .raw("value",BodyController::handleJson(msg,true)).finish());
  }

void BodyBridge::onWatch(World& world, const rapidjson::Value& msg, const ResultFn& sendResult) {
  const auto req  = JsonRead::str(msg,"req");
  auto       npcs = msg.FindMember("npcs");
  auto       rate = msg.FindMember("rate_hz");
  if(req.empty() || npcs==msg.MemberEnd() || !npcs->value.IsArray() || npcs->value.Size()>4 ||
     (rate!=msg.MemberEnd() && (!rate->value.IsInt() ||
                              (rate->value.GetInt()!=10 && rate->value.GetInt()!=20)))) {
    sendResult(req,false,"body_watch needs req, up to 4 npc symbols and rate_hz 10 or 20",{});
    return;
    }
  std::vector<Npc*> watched;
  for(const auto& name:npcs->value.GetArray()) {
    if(!name.IsString() || name.GetStringLength()==0 || name.GetStringLength()>128) {
      sendResult(req,false,"invalid body_watch npc symbol",{});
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
          sendResult(req,false,"ambiguous body_watch npc symbol: "+symbol,{});
          return;
          }
        }
      }
    if(npc==nullptr || std::find(watched.begin(),watched.end(),npc)!=watched.end()) {
      sendResult(req,false,npc==nullptr ? "unknown body_watch npc: "+symbol :
                                          "duplicate body_watch npc: "+symbol,{});
      return;
      }
    watched.push_back(npc);
    }
  const uint64_t periodMs = (rate==msg.MemberEnd() || rate->value.GetInt()==20) ? 50 : 100;
  if(BodyController::hasOwners()) {
    const auto reason = BodyController::updateWatch(watched,periodMs);
    if(std::string_view(reason)!="allowed") {
      sendResult(req,false,reason,{});
      return;
      }
    } else {
    resetObservations();
    if(!watched.empty()) {
      BodyObservations::Config config;
      config.periodMs      = periodMs;
      config.maxActors     = 4;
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

void BodyBridge::flushTelemetry(size_t bufferedBytes, const RawSendFn& trySendRaw, const SendFn& send) {
  if(!BodyObservations::enabled() || bufferedBytes>=MaxBodyBufferedBytes)
    return;
  if(BodyObservations::queuedCount()>0) {
    auto packet = BodyObservations::drainJson();
    if(trySendRaw(JsonWriter("body_observations").raw("packet",packet).finish()))
      BodyObservations::markDrainedSent();
    }
  if(BodyController::hasPendingEvents())
    send(BodyController::drainJson());
  for(auto& report:BodyController::drainPolicyJson())
    send(std::move(report));
  }
