#include "speechdirector.h"

#include <Tempest/Application>
#include <Tempest/Log>
#include <Tempest/SystemApi>

#include <algorithm>
#include <cmath>
#include <utility>

#include "base64.h"
#include "game/gamerules.h"
#include "game/bodycontroller.h"
#include "game/gamehost.h"
#include "game/storyscripthost.h"
#include "jsonread.h"
#include "jsonwriter.h"
#include "linecues.h"
#include "storygraph/exprjson.h"
#include "world/aiqueue.h"
#include "world/benchhooks.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldsound.h"

using namespace Tempest;

namespace {

constexpr uint32_t AddressedTail = 3000;  // a voice may last this much longer than its subtitle time
constexpr uint32_t MoodHoldMs    = 2000;  // the face of a line stays this long after it, then fades (a second)

// listening to the hero's voice, thinking of an answer (tickListener)
constexpr float    ListenRange = 1500;   // cm: who listens to the hero's voice is this near (talk.py PARTNER_CM)
constexpr float    ListenFront = 0.34f;  // ...and in front of him (cos of 70 degrees), unless he looks at it
constexpr uint64_t ListenAfter = 4000;   // ms after the key: it listens on until the final transcript, at most
constexpr uint64_t ThinkVoice  = 2500;   // ms after the text is done (idle): the voice may come that late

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

} // namespace

SpeechDirector::SpeechDirector(SendFn sendFn, ConnectedFn connectedFn, RefreshChronFn refreshFn)
  : send(std::move(sendFn)),
    isConnected(std::move(connectedFn)),
    refreshChronicle(std::move(refreshFn)) {
  lines.onStart = [this](const LineLibrary::Line& l) { onLineStarted(l); };
  }

void SpeechDirector::shutdown() {
  voices.clear();  // before the game's sound device goes
  chat.reset();
  }

void SpeechDirector::onStartLoading() {
  playerVoice.finish();
  if(chat!=nullptr) {
    chat->closeInput();
    chat->hideDeal("");
    }
  voices.clear();  // the world and its sound device are about to go
  lastLine.clear();
  originalLines.clear();
  lines.clear();
  listener.clear();
  listenerId      = {};
  lastAddresseeId = {};
  thinker.clear();
  thinkerId       = {};
  addressed.clear();
  pttHeld     = false;
  listenUntil = 0;
  thinkUntil  = 0;
  }

void SpeechDirector::onSessionUnload() {
  playerVoice.finish();
  voices.clear();
  listenerId      = {};
  lastAddresseeId = {};
  thinkerId       = {};
  for(auto& [sym,a]:addressed) {
    a.npcId = {};
    a.toId  = {};
    }
  }

Npc* SpeechDirector::resolveNpc(World& world, std::string_view symbol, modkit::EntityId& cachedId, bool* missing) {
  if(cachedId.valid()) {
    if(Npc* npc = world.findNpcByEntityId(cachedId))
      return npc;
    cachedId = {};
    }
  if(missing!=nullptr && *missing)
    return nullptr;
  if(symbol.empty())
    return nullptr;
  Npc* npc = AiNpc::npcBySymbol(world,symbol);
  if(npc!=nullptr) {
    cachedId = npc->entityId();
    } else if(missing!=nullptr) {
    *missing = true;
    }
  return npc;
  }

void SpeechDirector::onDisconnect() {
  playerVoice.finish();
  if(chat!=nullptr)
    chat->hideDeal("");  // nobody is there to carry it out
  }

void SpeechDirector::tick(World& world, uint64_t appTick) {
  playerVoice.tick(appTick);
  tickVoices(world,appTick);
  tickDeal(world);
  tickListener(world);
  tickAddressed(world);
  }

void SpeechDirector::tickChat(bool hideChat) {
  ensureChat();
  chat->setHidden(hideChat);
  chat->tick();
  }

bool SpeechDirector::lookupExternalMessage(std::string_view id, std::string_view& text, uint32_t& time) {
  if(lines.lookup(id,text,time))
    return true;
  if(!originalLines.empty())
    onOriginalLine(id);
  return false;
  }

bool SpeechDirector::lookupExternalSound(std::string_view file, std::vector<uint8_t>& wav) const {
  return lines.sound(file,wav);
  }

bool SpeechDirector::isBusy() const {
  for(const auto& v:voices)
    if(v.drainedAt==0)
      return true;
  // still thinking of the answer: the "Хм..." said at once was not it
  if(auto* w = GameHost::inst().activeWorld(); w!=nullptr && !thinker.empty() &&
     w->tickCount()<thinkUntil && thinkUntil<=w->tickCount()+ThinkMax)
    return true;
  return lines.pending();
  }

std::string SpeechDirector::storyLine(const std::string& npc, const std::string& text) {
  auto id = "AIB_G" + std::to_string(++graphLines);
  lines.add(id,npc,text);
  askVoice(id,npc,text);
  return id;
  }

void SpeechDirector::askVoice(const std::string& line, const std::string& npc, const std::string& text) {
  World* world = GameHost::inst().activeWorld();
  Npc*   who   = world!=nullptr ? AiNpc::npcBySymbol(*world,npc) : nullptr;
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

void SpeechDirector::voiceStoryLine(World& world, const rapidjson::Value& msg, std::string_view id) {
  // the voice comes to the line that is there: queued, or already started without one
  auto* l = lines.find(id);
  if(l==nullptr || l->voice!=nullptr || !JsonRead::boolean(msg,"stream",false))
    return;
  if(l->started) {
    const auto lastIt = lastLine.find(l->npc);
    if(lastIt==lastLine.end() || lastIt->second!=id)
      return;  // too late: the npc has moved on to its next line
    }
  l->voice = std::make_shared<VoiceBuffer>(uint32_t(JsonRead::integer(msg,"rate",24000)));
  if(!l->started)
    return;  // it starts with its voice
  // it started as a subtitle: the voice starts now, and the npc waits for it (shortened once it is all in)
  startVoice(*l);
  if(Npc* npc = AiNpc::npcBySymbol(world,l->npc))
    npc->setAiOutputBarrier(LineLibrary::streamedTime(*l),false);
  }

void SpeechDirector::onSay(World& world, const rapidjson::Value& msg, Npc* attachedNpc) {
  const auto symbol = std::string(JsonRead::str(msg,"npc"));
  const auto line   = std::string(JsonRead::str(msg,"line"));
  if(auto it = voicing.find(line); it!=voicing.end()) {
    voicing.erase(it);
    voiceStoryLine(world,msg,line);
    return;
    }
  Npc* pl  = world.player();
  Npc* npc = attachedNpc;
  if(npc==nullptr) {
    // a free npc (v6) may speak too, unless it is in a dialog or out of action
    npc = AiNpc::npcBySymbol(world,symbol);
    if(npc!=nullptr && (npc->isPlayer() || npc->isDead() || npc->isDown() || npc->isTalk() ||
                        GameHost::inst().isNpcInDialog(*npc)))
      npc = nullptr;
    }
  if(npc==nullptr || pl==nullptr) {
    Log::e("[ai] say: npc cannot speak now: ",symbol," ",line);
    return;
    }
  // whom it is said to (v15): another npc, or the hero
  const auto toSym = JsonRead::str(msg,"to");
  Npc*       to    = pl;
  if(!toSym.empty() && toSym!="PLAYER") {
    to = AiNpc::npcBySymbol(world,toSym);
    if(to==nullptr || to==npc || to->isDead() || to->isDown() || GameHost::inst().isNpcInDialog(*to)) {
      Log::e("[ai] say: no one to say it to: ",symbol," -> ",toSym," ",line);
      return;
      }
    }
  const std::string toId = to!=pl ? AiNpc::npcSymbol(world,*to) : std::string();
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
  const bool stream = JsonRead::boolean(msg,"stream",false);
  if(stream)
    voice = std::make_shared<VoiceBuffer>(uint32_t(JsonRead::integer(msg,"rate",24000)));
  auto& added  = lines.add(line,symbol,std::string(JsonRead::str(msg,"text")),std::move(wav),std::move(voice),
                           std::string(JsonRead::str(msg,"reply")));
  added.mood   = std::string(JsonRead::str(msg,"mood"));
  // its gestures and leak (v61)
  added.cues   = LineCues::read(msg,symbol,line,added.text,stream);
  added.filler = JsonRead::boolean(msg,"filler",false);
  added.to     = toId;
  if(!JsonRead::boolean(msg,"overlay",false)) {
    // to an npc it turns first: the line makes the two look at each other, but never turns the body
    if(to!=pl)
      npc->aiPush(AiQueue::aiTurnToNpc(to));
    npc->aiPush(AiQueue::aiOutput(*to,line,0));
    return;
    }
  // on the move (v6): not queued, so the npc keeps doing what it does (running, fighting)
  added.overlay = true;
  std::string_view text;
  uint32_t         time = 0;
  lines.lookup(line,text,time);  // starts it: voice stream, subtitle, line_started
  if(!added.wav.empty()) {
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

void SpeechDirector::onSayAudio(World& world, const rapidjson::Value& msg) {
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

void SpeechDirector::onSayFace(World& world, const rapidjson::Value& msg) {
  // the face of a line from its sound (v63): the voice of that line plays it, whichever comes first
  const auto line   = std::string(JsonRead::str(msg,"line"));
  const auto npcSym = JsonRead::str(msg,"npc");
  Npc*       npc    = AiNpc::npcBySymbol(world,npcSym);
  auto       track  = LineCues::readFace(msg);
  if(track!=nullptr && npc==nullptr)
    Log::e("[ai] say_face: no npc ",npcSym," for ",line);
  else if(track!=nullptr) {
    npc->setFaceTrack(std::move(track),line);
    Log::i("[ai] face track ",npcSym," ",line);
    }
  }

void SpeechDirector::onChatText(World& world, const rapidjson::Value& msg) {
  // the reply as it is generated: shown right away, its lines voice it later
  ensureChat();
  const auto symbol = JsonRead::str(msg,"npc");
  const auto text   = std::string(JsonRead::str(msg,"text"));
  Npc*       npc    = AiNpc::npcBySymbol(world,symbol);
  chat->upsertLine(JsonRead::str(msg,"reply"),
                   npc!=nullptr ? std::string(npc->displayName()) : std::string(symbol),
                   text,LineLibrary::durationFor(text));
  }

void SpeechDirector::onFeatToast(const rapidjson::Value& msg) {
  // a feat of the hero (v53): a quiet toast, nothing answers it
  ensureChat();
  chat->showFeat(std::string(JsonRead::str(msg,"title")),
                 std::string(JsonRead::str(msg,"text")),
                 std::string(JsonRead::str(msg,"icon")));
  if(refreshChronicle)
    refreshChronicle();  // a new feat or a shown epilogue: the diary's copy follows
  }

void SpeechDirector::onPttAudio(World& world, const rapidjson::Value& msg, uint64_t appTick) {
  playerVoice.audio(world,msg,appTick);
  }

void SpeechDirector::startVoice(const LineLibrary::Line& line) {
  auto&  host  = GameHost::inst();
  World* world = host.activeWorld();
  Npc*   npc   = world!=nullptr ? AiNpc::npcBySymbol(*world,line.npc) : nullptr;
  if(npc==nullptr || !host.hasSession())
    return;
  Voice v;
  v.line      = line.id;
  v.npc       = line.npc;
  v.npcId     = npc->entityId();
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

void SpeechDirector::correctBarrier(World& world, Voice& v) {
  if(v.sized)
    return;
  v.sized = true;
  Npc* npc = resolveNpc(world,v.npc,v.npcId,&v.npcMissing);
  const auto lastIt = lastLine.find(v.npc);
  if(npc==nullptr || lastIt==lastLine.end() || lastIt->second!=v.line)
    return;  // the npc has moved on
  const uint64_t end = v.startedAt + v.buf->durationMs() + LineLibrary::VoicePauseMs;
  const uint64_t now = world.tickCount();
  npc->setAiOutputBarrier(end>now ? end-now : 0,false);
  }

void SpeechDirector::tickVoices(World& world, uint64_t now) {
  for(auto& v:voices) {
    if(v.buf->isFinished() && !v.sized)
      correctBarrier(world,v);
    if(!v.effect.isEmpty())
      if(auto* npc = resolveNpc(world,v.npc,v.npcId,&v.npcMissing))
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

void SpeechDirector::onChatStatus(World& world, const rapidjson::Value& msg) {
  const auto status = JsonRead::str(msg,"status");
  // the npc thinks of its answer until it starts (the eyes aside, tickListener)
  Npc* thinkingNpc = nullptr;
  if(status=="thinking") {
    const auto npcSym = JsonRead::str(msg,"npc");
    if(!thinker.empty() && thinker!=npcSym)
      if(Npc* old = resolveNpc(world,thinker,thinkerId))
        old->thinkOfAnswer(0);
    if(thinker!=npcSym)
      thinkerId = {};
    thinker     = std::string(npcSym);
    thinkingNpc = resolveNpc(world,thinker,thinkerId);
    thinkUntil  = world.tickCount() + ThinkMax;
    Log::i("[ai] ",thinker," thinks of an answer");
    if(listener==thinker)
      listenUntil = 0;  // it heard him out
    }
  else if(status=="idle")
    thinkUntil = std::min(thinkUntil,world.tickCount() + ThinkVoice);
  else if(status=="error")
    thinkUntil = 0;

  if(chat==nullptr)
    return;
  if(status=="thinking") {
    if(thinkingNpc!=nullptr)
      chat->setStatus(std::string(thinkingNpc->displayName()) + " думает...");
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

void SpeechDirector::onTranscript(const rapidjson::Value& msg) {
  // what the player says: partial while he speaks, the final one as his line, to whom the server decided
  ensureChat();
  const auto text = std::string(JsonRead::str(msg,"text"));
  if(!JsonRead::boolean(msg,"final",true)) {
    chat->setPartial(text);
    // his words came: the one listening may nod
    if(World* world = GameHost::inst().activeWorld(); world!=nullptr && !listener.empty())
      if(Npc* npc = resolveNpc(*world,listener,listenerId))
        npc->heardWords();
    return;
    }
  const auto toSym = JsonRead::str(msg,"to");
  if(!toSym.empty()) {
    lastAddressee   = std::string(toSym);
    lastAddresseeId = {};
    }
  chat->setPartial("");
  chat->setStatus("");
  if(text.empty())
    return;
  std::string who = "Ты";
  const auto  to  = JsonRead::str(msg,"to_name");
  Bench::aiHeard(text,to);
  if(!to.empty())
    who.append(" -> ").append(to);
  const auto time = LineLibrary::durationFor(text);
  chat->addLine(std::move(who),text,time);

  // the hero and the one he speaks to look at each other
  World* world = GameHost::inst().activeWorld();
  Npc*   pl    = world!=nullptr ? world->player() : nullptr;
  Npc*   npc   = world!=nullptr ? AiNpc::npcBySymbol(*world,toSym) : nullptr;
  if(npc!=nullptr && !toSym.empty())
    lastAddresseeId = npc->entityId();
  if(pl!=nullptr && npc!=nullptr && npc!=pl) {
    pl->setTalkPartner(npc,time+1000);
    npc->setTalkPartner(pl,time+1000);
    }
  }

void SpeechDirector::onHush(World& world, const rapidjson::Value& msg) {
  const auto symbol = JsonRead::str(msg,"npc");
  lines.hush(symbol);
  // the voice stops with its source
  voices.erase(std::remove_if(voices.begin(),voices.end(),[&](const Voice& v) { return v.npc==symbol; }),
               voices.end());
  if(Npc* npc = AiNpc::npcBySymbol(world,symbol)) {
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
    if(Npc* to = AiNpc::npcBySymbol(world,l->to))
      to->stopListening();
  }

void SpeechDirector::ensureChat() {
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
    return isConnected() && world!=nullptr && world->player()!=nullptr && !host.isPaused();
    };
  chat->onDealAccept = [this](const std::string& deal, int32_t version) {
    send(JsonWriter("deal_accept").str("deal",deal).integer("version",version).finish());
    };
  chat->onDealDecline = [this](const std::string& deal, int32_t version) {
    send(JsonWriter("deal_decline").str("deal",deal).integer("version",version).finish());
    };
  SystemApi::addOverlay(chat.get());
  }

void SpeechDirector::onDealShow(World& world, const rapidjson::Value& msg) {
  ensureChat();
  auto readLines = [](const rapidjson::Value& m, const char* key) {
    std::vector<ChatOverlay::DealLine> out;
    if(auto it = m.FindMember(key); it!=m.MemberEnd() && it->value.IsArray())
      for(const auto& x : it->value.GetArray()) {
        ChatOverlay::DealLine l;
        l.item  = std::string(JsonRead::str(x,"item"));
        l.count = int32_t(JsonRead::integer(x,"count",1));
        l.text  = JsonRead::str(x,"text");
        out.push_back(std::move(l));
        }
    return out;
    };
  const auto symbol = JsonRead::str(msg,"npc");
  Npc*       npc    = AiNpc::npcBySymbol(world,symbol);
  chat->showDeal(std::string(JsonRead::str(msg,"deal")),int32_t(JsonRead::integer(msg,"version",1)),
                 npc!=nullptr ? std::string(npc->displayName()) : std::string(symbol),
                 readLines(msg,"npc_gives"),readLines(msg,"hero_gives"));
  tickDeal(world);
  }

void SpeechDirector::onDealHide(std::string_view deal) {
  if(chat!=nullptr)
    chat->hideDeal(deal);
  }

void SpeechDirector::tickDeal(World& world) {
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

std::string SpeechDirector::dealJson() const {
  if(chat==nullptr || chat->shownDeal().id.empty())
    return "null";
  const auto& d = chat->shownDeal();
  JsonWriter  j("deal_window");
  j.str("deal",d.id).integer("version",d.version).str("npc",d.npc);
  j.array("missing");
  for(const auto& l:d.heroGives)
    if(l.missing)
      j.item(l.item);
  j.endArray();
  j.array("npc_gives");
  for(const auto& l:d.npcGives)
    j.item(l.text);
  j.endArray();
  j.array("hero_gives");
  for(const auto& l:d.heroGives)
    j.item(l.text);
  j.endArray();
  j.boolean("sent",d.sent);
  return j.finish();
  }

std::string SpeechDirector::debugPressDeal() {
  ensureChat();
  return chat->canDeal() ? chat->pressDeal() : "blocked";
  }

std::string SpeechDirector::debugDeclineDeal() {
  ensureChat();
  return chat->canDeal() ? chat->declineDeal() : "blocked";
  }

bool SpeechDirector::canSpeak() const {
  auto&  host  = GameHost::inst();
  World* world = host.activeWorld();
  Npc*   pl    = world!=nullptr ? world->player() : nullptr;
  if(pl==nullptr || host.isPaused() || host.isInDialog() || pl->isDown())
    return false;
  if(!isConnected()) {
    host.onPrint("ИИ-сервер не подключён");
    return false;
    }
  return true;
  }

std::string SpeechDirector::focusSymbol(World& world) const {
  Npc* pl  = world.player();
  Npc* npc = pl!=nullptr ? pl->target() : nullptr;
  if(npc==nullptr || npc->isPlayer() || npc->isDead())
    return {};
  return AiNpc::npcSymbol(world,*npc);
  }

void SpeechDirector::submitChat(const std::string& text) {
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

Npc* SpeechDirector::pickListener(World& world) {
  Npc* pl = world.player();
  if(pl==nullptr)
    return nullptr;
  auto near = [&](Npc* n) {
    return n!=nullptr && n!=pl && !n->isDown() && n->isHuman() && (n->position()-pl->position()).length()<=ListenRange;
    };
  // the one he looks at, the one he spoke to last, else the nearest in front of him
  if(Npc* f = pl->target(); near(f))
    return f;
  if(Npc* n = lastAddressee.empty() ? nullptr : resolveNpc(world,lastAddressee,lastAddresseeId); near(n))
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

void SpeechDirector::tickListener(World& world) {
  const uint64_t now = world.tickCount();
  Npc*           pl  = world.player();
  if(!listener.empty()) {
    Npc* npc = resolveNpc(world,listener,listenerId);
    if(npc!=nullptr && pl!=nullptr && (pttHeld || (now<listenUntil && listenUntil<=now+ListenAfter))) {
      npc->listenTo(500,pl);
      // the two look at each other while he speaks
      npc->setTalkPartner(pl,1000);
      pl->setTalkPartner(npc,1000);
      } else {
      if(npc!=nullptr)
        npc->stopListening();
      listener.clear();
      listenerId = {};
      }
    }
  if(!thinker.empty()) {
    Npc* npc = resolveNpc(world,thinker,thinkerId);
    if(npc!=nullptr && pl!=nullptr && now<thinkUntil && thinkUntil<=now+ThinkMax) {
      npc->thinkOfAnswer(500);
      npc->setTalkPartner(pl,1000);  // the eyes go aside from him, he stays the one it talks to
      } else {
      if(npc!=nullptr)
        npc->thinkOfAnswer(0);
      thinker.clear();
      thinkerId = {};
      }
    }
  }

void SpeechDirector::tickAddressed(World& world) {
  const uint64_t now = world.tickCount();
  for(auto it=addressed.begin(); it!=addressed.end();) {
    auto& a   = it->second;
    Npc*  npc = resolveNpc(world,it->first,a.npcId);
    Npc*  to  = resolveNpc(world,a.to,a.toId);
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

void SpeechDirector::sendPtt(std::string_view type, std::string_view audio) {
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
    if(npc!=nullptr && (npc->entityId()!=listenerId || AiNpc::npcSymbol(*world,*npc)!=listener)) {
      if(Npc* old = listener.empty() ? nullptr : resolveNpc(*world,listener,listenerId))
        old->stopListening();
      listener   = AiNpc::npcSymbol(*world,*npc);
      listenerId = npc->entityId();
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

void SpeechDirector::onLineStarted(const LineLibrary::Line& line) {
  const bool voiced = !line.wav.empty() || line.voice!=nullptr;
  if(line.npc==thinker && !line.filler)
    thinkUntil = 0;  // it answers: the eyes come back (tickListener); "Хм..." is said thinking
  send(JsonWriter("line_started").str("npc",line.npc).str("line",line.id).boolean("voiced",voiced).finish());
  lastLine[line.npc] = line.id;
  if(line.voice!=nullptr)
    startVoice(line);
  World*      world = GameHost::inst().activeWorld();
  Npc*        npc   = world!=nullptr ? AiNpc::npcBySymbol(*world,line.npc) : nullptr;
  Npc*        to    = world!=nullptr && !line.to.empty() ? AiNpc::npcBySymbol(*world,line.to) : nullptr;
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
      for(const auto& c:line.cues->cues)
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
        addressed[line.npc] = Addressed{line.to,line.id,npc->entityId(),to->entityId(),
                                        world->tickCount()+line.time+AddressedTail,0};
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

void SpeechDirector::onOriginalLine(std::string_view id) {
  auto it = originalLines.find(id);
  if(it==originalLines.end())
    return;
  const auto pending = std::move(it->second);
  originalLines.erase(it);
  send(JsonWriter("line_started").str("npc",pending.npc).str("line",pending.wireId).boolean("voiced",true).finish());
  lastLine[pending.npc] = pending.wireId;
  std::string name = pending.npc;
  if(auto* world = GameHost::inst().activeWorld())
    if(auto* n = AiNpc::npcBySymbol(*world,pending.npc))
      name = std::string(n->displayName());
  // said to an npc (v15)
  if(!pending.to.empty())
    if(auto* world = GameHost::inst().activeWorld())
      if(auto* n = AiNpc::npcBySymbol(*world,pending.to))
        name += " -> " + std::string(n->displayName());
  const auto text = std::string(GameHost::inst().messageByName(id));
  ensureChat();
  chat->addLine(std::move(name),text,LineLibrary::durationFor(text));
  }
