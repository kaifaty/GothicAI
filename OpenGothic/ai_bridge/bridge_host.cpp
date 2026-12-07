#include "bridge_host.h"

#include <Tempest/Log>

#include <ctime>
#include <random>
#include <string>
#include <utility>

#include "aibridge_impl.h"
#include "commandline.h"
#include "game/bodycontroller.h"
#include "game/herodeed.h"
#include "game/serialize.h"
#include "jsonread.h"
#include "jsonwriter.h"
#include "modbridge.h"
#include "world/benchhooks.h"

using namespace Tempest;

namespace BridgeHost {

std::string newBranchId() {
  static std::mt19937_64 rng{std::random_device{}() ^ uint64_t(std::time(nullptr))};
  static const char*     hex = "0123456789abcdef";
  std::string id;
  for(int i=0; i<2; ++i) {
    uint64_t v = rng();
    for(int k=0; k<16; ++k, v>>=4)
      id += hex[v&0xF];
    }
  return id;
  }

} // namespace BridgeHost

void AiBridge::Impl::bindHost() {
  auto& host = GameHost::inst();
  host.onTick              .bind(this,&AiBridge::Impl::onTick);
  host.onStartLoading      .bind(this,&AiBridge::Impl::onStartLoading);
  // the voices play on the session's sound device: let them go before it (quitting the game, back to the menu)
  host.onSessionUnload     .bind(this,&AiBridge::Impl::onSessionUnload);
  host.onWorldLoaded       .bind(this,&AiBridge::Impl::onWorldLoaded);
  host.onExternalPerception.bind(this,&AiBridge::Impl::onPerception);
  host.onObservedPerception.bind(this,&AiBridge::Impl::onObservedPerception);
  host.onPhysicsNoiseHeard .bind(this,&AiBridge::Impl::onPhysicsNoiseHeard);
  host.onCombatHit         .bind(this,&AiBridge::Impl::onCombatHit);
  host.onHeroDeed          .bind(this,&AiBridge::Impl::onHeroDeed);
  host.onModFact           .bind(this,&AiBridge::Impl::onModFact);
  host.onModCatalogChanged .bind(this,&AiBridge::Impl::onModCatalogChanged);
  host.interceptPerception = [this](Npc& self, Npc& other, Npc* victim, PercType perc, const HeroDeed* deed) {
    World* world = GameHost::inst().activeWorld();
    // the wolves' own (they leave the hero be) without the server too: the console drives them on the bench
    return world!=nullptr &&
           (beasts.intercept(*world,self,other,victim,perc) ||
            (connected && observer.intercept(*world,self,other,victim,perc,deed,
                                             deed!=nullptr ? session.branch+"/deed-"+std::to_string(deed->id) : "")));
    };
  host.interceptSvm = [this](Npc& npc, std::string_view svm, std::string_view line, Npc* target, bool overlay) {
    return onSvmLine(npc,svm,line,target,overlay);
    };
  host.consoleCommandFn = [this](std::string_view cmd, std::string& reply) {
    return onConsoleCommand(cmd,reply);
    };
  host.externalMessageFn = [this](std::string_view id, std::string_view& text, uint32_t& time) {
    if(lines.lookup(id,text,time))
      return true;
    if(!originalLines.empty())
      onOriginalLine(id);
    return false;
    };
  GameServices::inst().externalSoundFn = [this](std::string_view file, std::vector<uint8_t>& wav) {
    return lines.sound(file,wav);
    };
  // both run on the loading thread
  host.saveExtFn = [this](Serialize& fout) {
    std::lock_guard<std::mutex> guard(saveSync);
    fout.setEntry(BridgeHost::SaveEntry);
    fout.write(saveRecord);
    };
  host.sessionStartFn = [this](Serialize* fin) {
    std::string rec;
    if(fin!=nullptr && fin->setEntry(BridgeHost::SaveEntry))
      fin->read(rec);
    std::lock_guard<std::mutex> guard(saveSync);
    pendingSession  = true;
    pendingFromSave = fin!=nullptr;
    pendingRecord   = std::move(rec);
    };
  debugTimer.timeout.bind(this,&AiBridge::Impl::runDebug);
  bodyTimer.timeout.bind(this,&AiBridge::Impl::pumpBodyControl);
  bodyTimer.start(50);
  fate.setAsk([](std::string kind, std::string killer, std::string name,
                 std::function<void(const FateCard&)> answer) {
    AiBridge::requestFateCard(std::move(kind),std::move(killer),std::move(name),std::move(answer));
    });
  necro.onEnd = [this]() {
    if(auto w = GameHost::inst().activeWorld())
      fate.finish(*w,"wrath",true);
    };
  host.takeGameEnd = [this](std::string_view kind) {
    auto w = GameHost::inst().activeWorld();
    if(w==nullptr)
      return false;
    fate.finish(*w,kind,false);
    return true;
    };
  if(Bench::isActive())
    Bench::aiReached = [this](std::string_view key, std::string_view stage) {
      return (key=="necro" && necro.reached(stage)) || (key=="fate" && fate.reached(stage));
      };
  if(Bench::isActive())
    Bench::npcView = [](World& world, std::string_view npc) {
      // The production npc_view writer, for native stands without a server (body-traces).
      rapidjson::Document names(rapidjson::kArrayType);
      names.PushBack(rapidjson::Value(npc.data(),rapidjson::SizeType(npc.size()),names.GetAllocator()),names.GetAllocator());
      return NpcView([](std::string&&) {}).views(world,names);
      };
  if(Bench::isActive())
    Bench::aiBusy = [this]() {
      for(auto& v:voices)
        if(v.drainedAt==0)
          return true;
      // still thinking of the answer: the "Хм..." said at once was not it
      if(auto w = GameHost::inst().activeWorld(); w!=nullptr && !thinker.empty() &&
         w->tickCount()<thinkUntil && thinkUntil<=w->tickCount()+AiBridge::Impl::ThinkMax)
        return true;
      return lines.pending();
      };
  lines.onStart = [this](const LineLibrary::Line& l) { onLineStarted(l); };
  graph.chosen  = [this](Npc& npc, const std::string& node) {
    if(auto world = GameHost::inst().activeWorld())
      triggers.onDialog(*world,npc,node);
    };
  ctrl.onFollowEnded = [this](const std::string& npc, std::string_view) {
    // following on its own ended: back to its routine (the server takes it again if it wants)
    std::string err;
    if(auto world = GameHost::inst().activeWorld())
      ctrl.detach(*world,npc,"follow_ended",err);
    };
  }

void AiBridge::Impl::unbindHost() {
  auto& host = GameHost::inst();
  host.takeGameEnd = nullptr;
  host.onTick              .ubind(this,&AiBridge::Impl::onTick);
  host.onStartLoading      .ubind(this,&AiBridge::Impl::onStartLoading);
  host.onSessionUnload     .ubind(this,&AiBridge::Impl::onSessionUnload);
  host.onWorldLoaded       .ubind(this,&AiBridge::Impl::onWorldLoaded);
  host.onExternalPerception.ubind(this,&AiBridge::Impl::onPerception);
  host.onObservedPerception.ubind(this,&AiBridge::Impl::onObservedPerception);
  host.onPhysicsNoiseHeard .ubind(this,&AiBridge::Impl::onPhysicsNoiseHeard);
  host.onCombatHit         .ubind(this,&AiBridge::Impl::onCombatHit);
  host.onHeroDeed          .ubind(this,&AiBridge::Impl::onHeroDeed);
  host.onModFact           .ubind(this,&AiBridge::Impl::onModFact);
  host.onModCatalogChanged .ubind(this,&AiBridge::Impl::onModCatalogChanged);
  host.interceptPerception = nullptr;
  host.interceptSvm       = nullptr;
  host.consoleCommandFn  = nullptr;
  host.externalMessageFn = nullptr;
  GameServices::inst().externalSoundFn = nullptr;
  host.saveExtFn         = nullptr;
  host.sessionStartFn    = nullptr;
  Bench::aiBusy          = nullptr;
  Bench::aiReached       = nullptr;
  Bench::npcView         = nullptr;
  }

void AiBridge::Impl::onStartLoading() {
  playerVoice.finish();
  if(GameHost::inst().loadState()==GameHost::LoadState::Saving) {
    // the same session continues after saving: npc's stay attached
    saving = true;
    return;
    }
  saving = false;
  // Deliver cancellation with the old identity before reset invalidates and clears its
  // bounded event stream. The loading notification follows it on the same transport.
  BodyController::cancelPending("loading");
  if(connected)
    send(BodyController::drainJson());
  resetBodyObservations();
  if(chat!=nullptr) {
    chat->closeInput();
    chat->hideDeal("");
    }
  voices.clear();  // the world and its sound device are about to go
  lastLine.clear();
  originalLines.clear();
  lines.clear();
  listener.clear();
  thinker.clear();
  pttHeld = false;
  listenUntil = thinkUntil = 0;
  if(auto world = GameHost::inst().activeWorld())
    observer.cancelDeeds(*world);
  observer.clear();
  view.clear();
  Log::i("[story] ",graph.status(),"; ",triggers.status());
  // the server sends the patches of the new branch
  graph.clear();
  triggers.clear();
  triggers.clearWorld();
  runtime.clear();
  story.clear();
  necro.clear();
  fate.clear();
  if(auto world = GameHost::inst().activeWorld()) {
    ctrl.detachAll(*world,"loading");
    beasts.releaseAll(*world);
    } else {
    ctrl.dropAll("loading");
    }
  beasts.clear();
  send(JsonWriter("loading").finish());
  }

void AiBridge::Impl::onWorldLoaded() {
  if(saving) {
    saving = false;
    send(JsonWriter("saved").str("branch",session.branch).integer("seq",session.seq).finish());
    return;
    }
  const bool newGame = takePendingSession();
  if(newGame && !CommandLine::inst().doIntro() && GameHost::inst().activeWorld()!=nullptr)
    skipIntro(*GameHost::inst().activeWorld());
  sendWorld("world_loaded",GameHost::inst().activeWorld());
  sendModCatalog(GameHost::inst().activeWorld());
  }

void AiBridge::Impl::sendModCatalog(World* world) {
  if(!connected || world==nullptr)
    return;
  std::string msg = ModBridge::buildCatalogJson(*world);
  if(!msg.empty())
    send(std::move(msg));
  }

void AiBridge::Impl::onModCatalogChanged() {
  sendModCatalog(GameHost::inst().activeWorld());
  }

void AiBridge::Impl::onModFact(const modkit::ModFact& fact) {
  if(!connected)
    return;
  send(ModBridge::buildFactJson(fact));
  }

void AiBridge::Impl::skipIntro(World& world) {
  // -nointro (autotests): the important dialogs of those around the hero at the start count as told, as
  // `debug skip_important` does: Xardas does not stop him for his first talk (and the addon's intro video)
  auto* sh = world.rules().storyHost();
  if(sh==nullptr)
    return;
  Npc* pl = world.player();
  if(pl==nullptr)
    return;
  uint32_t near = 0;
  for(uint32_t i=0; i<world.npcCount(); ++i) {
    Npc* npc = world.npcById(i);
    if(npc==nullptr || npc==pl || npc->qDistTo(*pl)>BridgeHost::IntroCm*BridgeHost::IntroCm)
      continue;
    sh->skipImportantInfos(*npc,*pl);
    near++;
    }
  Log::i("[ai] no intro: the important dialogs of ",near," npc's around the hero count as told");
  }

bool AiBridge::Impl::takePendingSession() {
  bool        pending  = false;
  bool        fromSave = false;
  std::string rec;
  {
    std::lock_guard<std::mutex> guard(saveSync);
    std::swap(pending,pendingSession);
    fromSave = pendingFromSave;
    rec      = std::move(pendingRecord);
  }
  if(!pending) {
    // a world change: same line of play
    if(!session.branch.empty())
      return false;
    startBranch("",0,"new_game");
    return true;
    }
  std::string parent;
  int64_t     parentSeq = 0;
  if(fromSave && !rec.empty()) {
    rapidjson::Document doc;
    doc.Parse(rec.c_str(),rec.size());
    if(!doc.HasParseError() && doc.IsObject()) {
      parent    = std::string(JsonRead::str(doc,"branch"));
      parentSeq = JsonRead::integer(doc,"seq",0);
      }
    }
  startBranch(std::move(parent),parentSeq,fromSave ? "load" : "new_game");
  return !fromSave;
  }

void AiBridge::Impl::startBranch(std::string parent, int64_t parentSeq, std::string_view reason) {
  session.branch    = BridgeHost::newBranchId();
  session.parent    = std::move(parent);
  session.parentSeq = session.parent.empty() ? 0 : parentSeq;
  session.seq       = session.parentSeq;
  session.reason    = std::string(reason);
  updateSaveRecord();
  if(session.parent.empty())
    Log::i("[ai] session ",session.branch," (",reason,")"); else
    Log::i("[ai] session ",session.branch," (",reason," from ",session.parent,"@",session.parentSeq,")");
  sendSession();
  refreshChronicle();
  }

void AiBridge::Impl::sendSession() {
  if(session.branch.empty())
    return;
  JsonWriter j("session");
  j.str("branch",session.branch);
  if(!session.parent.empty())
    j.str("parent",session.parent).integer("parent_seq",session.parentSeq);
  j.str("reason",session.reason);
  send(j.finish());
  }

void AiBridge::Impl::updateSaveRecord() {
  auto rec = JsonWriter("ai_session").str("branch",session.branch).integer("seq",session.seq).finish();
  std::lock_guard<std::mutex> guard(saveSync);
  saveRecord = std::move(rec);
  }

void AiBridge::Impl::onPerception(Npc& self, Npc& other, Npc* victim, PercType perc) {
  if(auto world = GameHost::inst().activeWorld())
    ctrl.perception(*world,self,other,victim,perc);
  }

void AiBridge::Impl::onObservedPerception(Npc& self, Npc& other, Npc* victim, PercType perc) {
  if(!connected)
    return;
  if(auto world = GameHost::inst().activeWorld())
    observer.perception(*world,self,other,victim,perc);
  }

void AiBridge::Impl::onHeroDeed(const HeroDeed& d) {
  if(!connected)
    return;
  const bool npcDeed = d.culprit.npc!="PLAYER";
  JsonWriter j(npcDeed ? "npc_deed" : "hero_deed");
  if(npcDeed)
    j.str("culprit",d.culprit.npc).integer("culprit_guild",d.culprit.guild)
     .integer("culprit_npctype",d.culprit.npctype);
  j.str("id",session.branch+"/deed-"+std::to_string(d.id))
   .str("kind",d.kind).str("item",d.item).integer("count",int64_t(d.count))
   .str("owner",d.owner.npc).integer("owner_guild",d.ownerGuild)
   .integer("owner_npc_guild",d.owner.guild).integer("owner_npctype",d.owner.npctype)
   .boolean("item_dropped",d.itemDropped)
   .str("room",d.room).str("room_owner",d.roomOwner.npc).integer("room_guild",d.roomGuild)
   .integer("room_owner_guild",d.roomOwner.guild).integer("room_owner_npctype",d.roomOwner.npctype)
   .str("chest",d.chest).str("chest_owner",d.chestOwner.npc).integer("chest_guild",d.chestGuild)
   .integer("chest_owner_guild",d.chestOwner.guild).integer("chest_owner_npctype",d.chestOwner.npctype)
   .str("victim",d.victim.npc).integer("victim_guild",d.victim.guild).integer("victim_npctype",d.victim.npctype)
   .boolean("victim_is_monster",d.victimIsMonster).boolean("victim_is_sheep",d.victimIsSheep)
   .boolean("victim_tough_guy",d.victimToughGuy).boolean("victim_in_fight",d.victimInFight)
   .boolean("victim_enemy",d.victimEnemy).boolean("victim_started_fight",d.victimStartedFight)
   .integer("hero_guild",d.heroGuild)
   .object("position").num("x",d.position.x).num("y",d.position.y).num("z",d.position.z).end()
   .str("waypoint",d.waypoint).integer("day",d.day).integer("hour",d.hour).integer("minute",d.minute)
   .array("witnesses");
  for(auto& witness:d.witnesses)
    j.item(witness.npc);
  j.endArray().array("witnesses_metadata");
  for(auto& witness:d.witnesses)
    j.object().str("npc",witness.npc).integer("guild",witness.guild).integer("npctype",witness.npctype).end();
  j.endArray();
  if(d.kind=="pickpocket") {
    const auto inventory = [&](std::string_view key, const std::vector<HeroDeed::InventoryItem>& items) {
      j.array(key);
      for(auto& item:items)
        j.object().str("item",item.item).integer("count",int64_t(item.count)).end();
      j.endArray();
      };
    inventory("inventory_before",d.inventoryBefore);
    inventory("inventory_after",d.inventoryAfter);
    j.integer("picked_pocket_before",d.pickedPocketBefore).integer("picked_pocket_after",d.pickedPocketAfter)
     .boolean("caught",d.caught);
    }
  send(j.finish());
  }

void AiBridge::Impl::onPhysicsNoiseHeard(Npc& self, const PhysicsNoise& noise) {
  if(!connected)
    return;
  if(auto world = GameHost::inst().activeWorld())
    observer.physicsNoise(*world,self,noise);
  }

void AiBridge::Impl::onCombatHit(Npc& npc, Npc& by, int32_t damage, std::string_view kind) {
  auto& host  = GameHost::inst();
  auto* world = host.activeWorld();
  auto* hero  = world!=nullptr ? world->player() : nullptr;
  if(!connected || hero==nullptr || host.isInDialog() || damage<=0)
    return;
  const auto nearbyHuman = [&](const Npc& who) {
    return !who.isPlayer() && world->rules().isHumanGuild(who.guild()) && who.qDistTo(*hero)<=3000.f*3000.f;
    };
  if(!nearbyHuman(npc) && !nearbyHuman(by))
    return;
  send(JsonWriter("combat_hit")
         .str("npc",npc.isPlayer() ? "PLAYER" : npcSymbol(*world,npc))
         .str("by",by.isPlayer() ? "PLAYER" : npcSymbol(*world,by))
         .integer("damage",damage).integer("hp",npc.attribute(ATR_HITPOINTS))
         .integer("hp_max",npc.attribute(ATR_HITPOINTSMAX))
         .boolean("down",npc.isDown()).boolean("dead",npc.isDead()).str("kind",kind).finish());
  }

bool AiBridge::Impl::onSvmLine(Npc& npc, std::string_view svm, std::string_view line, Npc* target, bool overlay) {
  auto* world = GameHost::inst().activeWorld();
  if(world==nullptr || npc.isPlayer() || !world->rules().isHumanGuild(npc.guild()))
    return false;
  const auto symbol   = npcSymbol(*world,npc);
  const auto duration = world->rules().messageTime(line);
  if(!connected || !replaceSvm) {
    Log::i("[ai] native svm ",symbol," ",svm," line=",line," game_ms=",world->tickCount(),
           " duration_ms=",duration);
    return false;
    }
  send(JsonWriter("svm_line")
         .str("id","svm-"+std::to_string(++svmLines))
         .str("npc",symbol)
         .str("svm",storygraph::ident(svm))
         .str("text",world->rules().messageByName(line))
         .str("target",target!=nullptr ? npcSymbol(*world,*target) : "")
         .boolean("overlay",overlay)
         .finish());
  Log::i("[ai] svm_line ",symbol," ",svm," game_ms=",world->tickCount()," duration_ms=",duration);
  return true;
  }

void AiBridge::Impl::refreshChronicle() {
  if(!connected)
    return;
  const auto req = "chronicle:"+std::to_string(++chronicleRequests);
  // The diary reads GameHost's copy: the game is paused while it is open, and the bridge answers nothing then.
  chronicleCallbacks.emplace(req,[](const ChronicleData& data) { GameHost::inst().setChronicle(data); });
  send(JsonWriter("chronicle_get").str("req",req).finish());
  }
