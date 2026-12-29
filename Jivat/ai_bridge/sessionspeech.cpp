#include "sessionspeech.h"

#include "base64.h"
#include "bridge_host.h"
#include "jsonread.h"
#include "jsonwriter.h"
#include "modbridge.h"
#include "modkit/modhost.h"
#include "utils/utf8.h"

#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <utility>

#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>

namespace {

using Audience = GameSession::ReplyAudience;

std::string toBase64(std::span<const uint8_t> bytes) {
  constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((bytes.size()+2)/3*4);
  for(size_t i=0; i<bytes.size(); i+=3) {
    const uint32_t bits = (uint32_t(bytes[i])<<16) |
                          (i+1<bytes.size() ? uint32_t(bytes[i+1])<<8 : 0u) |
                          (i+2<bytes.size() ? uint32_t(bytes[i+2]) : 0u);
    out += digits[bits>>18];
    out += digits[(bits>>12)&63];
    out += i+1<bytes.size() ? digits[(bits>>6)&63] : '=';
    out += i+2<bytes.size() ? digits[bits&63] : '=';
    }
  return out;
  }

bool validText(std::string_view text, size_t limit) {
  if(text.size()>limit || text.find('\0')!=std::string_view::npos || !GothicText::valid(text))
    return false;
  for(size_t offset=0; offset<text.size();)
    if(!GothicText::isSpace(GothicText::next(text,offset)))
      return true;
  return text.empty();
  }

bool readWav(std::string_view encoded, std::vector<uint8_t>& wav) {
  if(encoded.size()>1024000)
    return false;
  wav=fromBase64(encoded);
  // The legacy decoder skips unknown characters. Require a canonical encoding
  // before passing any untrusted bytes on to a client.
  return wav.size()>=44 && std::memcmp(wav.data(),"RIFF",4)==0 &&
         std::memcmp(wav.data()+8,"WAVE",4)==0 && toBase64(wav)==encoded;
  }

}

struct SessionSpeech::Impl {
  struct Pending {
    uint32_t source;
    uint64_t sequence;
    modkit::EntityId npc;
    Audience audience;
    uint64_t started;
    };

  explicit Impl(GameSession& game) : game(game) {}

  GameSession& game;
  std::map<uint32_t,Pending> turns;
  uint32_t nextTurn = 1;
  std::string hello;
  std::string lastCatalog;
  enum class Link { Connecting, Open, Ready, Closed };
  std::atomic<Link> link{Link::Connecting};
  std::mutex sync;
  std::vector<std::string> inbox;
  ix::WebSocket ws;

  void cancel(const Pending& turn) {
    game.finishNpcTurn(turn.source,turn.sequence,Audience::Cancel);
    }

  void receive(const ix::WebSocketMessagePtr& msg) {
    // Only the pump touches the game, including on connection loss.
    switch(msg->type) {
      case ix::WebSocketMessageType::Open:
        link=Link::Open;
        break;
      case ix::WebSocketMessageType::Close:
      case ix::WebSocketMessageType::Error:
        link=Link::Closed;
        break;
      case ix::WebSocketMessageType::Message: {
        std::lock_guard lock(sync);
        if(link==Link::Ready && msg->str.size()<=1024*1024 && inbox.size()<64)
          inbox.push_back(msg->str);
        break;
        }
      default:
        break;
      }
    }
  };

SessionSpeech::SessionSpeech(GameSession& game, std::string url) : impl(std::make_unique<Impl>(game)) {
  JsonWriter hello("hello");
  hello.integer("protocol",BridgeHost::protocolVersion()).str("client","coop").str("codepage","UTF-8");
  ModBridge::appendHelloWorldPack(hello,game.world());
  impl->hello=hello.finish();
  ix::initNetSystem();
  if(url.ends_with('/'))
    url.pop_back();
  impl->ws.setUrl(url+"/coop");
  // A new connection must never inherit either a completed hello or pending turns.
  impl->ws.disableAutomaticReconnection();
  impl->ws.setOnMessageCallback([this](const ix::WebSocketMessagePtr& msg) { impl->receive(msg); });
  impl->ws.start();
  }

SessionSpeech::~SessionSpeech() {
  impl->ws.stop();
  ix::uninitNetSystem();
  for(const auto& entry:impl->turns)
    impl->cancel(entry.second);
  }

bool SessionSpeech::connected() const {
  return impl->link==Impl::Link::Ready;
  }

size_t SessionSpeech::pending() const {
  return impl->turns.size();
  }

bool SessionSpeech::submit(uint32_t source, uint64_t sequence, modkit::EntityId npc,
                           std::string_view persona, std::string_view name, Audience audience,
                           std::span<const uint32_t> listeners, std::string_view text,
                           std::span<const uint8_t> pcm, uint64_t nowMs) {
  if(!connected() || !impl->nextTurn || pending()>=64 || audience==Audience::Cancel ||
     persona.empty() || !validText(persona,256) || !validText(name,256) ||
     text.empty()==pcm.empty() || !validText(text,2048) || pcm.size()>512000 || pcm.size()%2!=0)
    return false;
  const auto turn=impl->game.beginNpcTurn(source,sequence,npc,listeners);
  if(!turn)
    return false;
  const uint32_t id=impl->nextTurn++;
  const Impl::Pending request{source,sequence,npc,audience,nowMs};
  if(turn->witnesses.size()>64) {
    impl->cancel(request);
    return false;
    }
  // Snapshot the saved fact log before this turn, including removals and
  // replacements. WebSocket ordering binds the snapshot to the next request.
  JsonWriter catalog("mod_catalog");
  catalog.raw("facts",impl->game.modHost().stateStore().serializeFactsJson());
  auto facts=catalog.finish();
  if(facts!=impl->lastCatalog) {
    if(facts.size()>1024*1024 || !impl->ws.sendText(facts).success) {
      impl->cancel(request);
      return false;
      }
    impl->lastCatalog=std::move(facts);
    }
  JsonBuilder msg;
  msg.startObject().str("type","npc_turn").integer("turn",id).integer("participant",turn->participant)
     .str("speaker",std::to_string(turn->speaker.raw)).str("addressee",std::to_string(npc.raw))
     .str("npc",persona).str("name",name.empty() ? "" : name).array("witnesses");
  for(auto witness:turn->witnesses)
    msg.item(int64_t(witness));
  msg.endArray();
  if(pcm.empty())
    msg.str("text",text);
  else
    msg.str("pcm",toBase64(pcm));
  if(!connected() || !impl->ws.sendText(msg.endObject().finish()).success) {
    impl->cancel(request);
    return false;
    }
  impl->turns.emplace(id,request);
  return true;
  }

void SessionSpeech::pump(uint64_t nowMs, const Listeners& listeners, const Deliver& deliver) {
  auto expected=Impl::Link::Open;
  if(impl->link==expected) {
    // Never call IX while holding the inbox mutex. Close or Error can arrive
    // during the send and must take precedence over a successful enqueue.
    const bool sent=impl->ws.sendText(impl->hello).success;
    impl->link.compare_exchange_strong(expected,sent ? Impl::Link::Ready : Impl::Link::Closed);
    }
  std::vector<std::string> queue;
  {
    std::lock_guard lock(impl->sync);
    queue.swap(impl->inbox);
  }
  for(auto it=impl->turns.begin(); it!=impl->turns.end();) {
    const auto& turn=it->second;
    if(!connected() || nowMs-turn.started>=TimeoutMs ||
       !impl->game.npcTurnPending(turn.source,turn.sequence)) {
      impl->cancel(turn);
      it=impl->turns.erase(it);
      } else {
      ++it;
      }
    }
  for(const auto& message:queue) {
    if(!connected())
      return;
    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseValidateEncodingFlag>(message.data(),message.size());
    if(doc.HasParseError() || JsonRead::str(doc,"type")!="npc_reply" ||
       !doc.HasMember("turn") || !doc["turn"].IsUint())
      continue;
    const auto it=impl->turns.find(doc["turn"].GetUint());
    if(it==impl->turns.end())
      continue;
    const auto turn=it->second;
    impl->turns.erase(it);
    const auto text=JsonRead::str(doc,"text");
    std::vector<uint8_t> wav;
    if(!deliver || (doc.HasMember("error") && !doc["error"].IsNull()) || text.empty() || !validText(text,2048) ||
       (doc.HasMember("wav") && !doc["wav"].IsNull() && !readWav(JsonRead::str(doc,"wav"),wav))) {
      impl->cancel(turn);
      continue;
      }
    std::vector<uint32_t> audible;
    if(turn.audience==Audience::Audible && listeners)
      audible=listeners(turn.npc);
    const auto routes=impl->game.finishNpcTurn(turn.source,turn.sequence,turn.audience,audible);
    for(auto route:routes) {
      if(!connected())
        return;
      deliver(route,text,wav);
      }
    }
  }
