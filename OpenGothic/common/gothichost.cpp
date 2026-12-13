#include "gothic.h"

#include "game/definitions/basescripts.h"
#include "game/definitions/musicdefinitions.h"
#include "game/definitions/nativebasecatalog.h"
#include "game/definitions/particlecontent.h"
#include "gamemusic.h"

bool Gothic::isDialogActive() const {
  return isDialogActiveFn();
  }

void Gothic::emitHeroDeed(const HeroDeed& deed) {
  onHeroDeed(deed);
  }

void Gothic::emitCombatHit(Npc& npc, Npc& other, int32_t lost, std::string_view kind) {
  onCombatHit(npc,other,lost,kind);
  }

void Gothic::emitObservedPerception(Npc& npc, Npc& player, Npc* victim, PercType type) {
  onObservedPerception(npc,player,victim,type);
  }

void Gothic::emitExternalPerception(Npc& npc, Npc& player, Npc* victim, PercType type) {
  onExternalPerception(npc,player,victim,type);
  }

void Gothic::emitPhysicsNoiseHeard(Npc& npc, const PhysicsNoise& noise) {
  onPhysicsNoiseHeard(npc,noise);
  }

void Gothic::emitPrint(std::string_view text) {
  onPrint(text);
  }

bool Gothic::takePerception(Npc& npc, Npc& player, Npc* victim, PercType type, const HeroDeed* deed) {
  return interceptPerception && interceptPerception(npc,player,victim,type,deed);
  }

bool Gothic::setMusic(std::string_view name, uint8_t tags) {
  if(auto* theme = musicDef()[name]) {
    GameMusic::inst().setMusic(*theme,GameMusic::Tags(tags));
    return true;
    }
  return false;
  }

const std::vector<ItmFlags>& Gothic::inventoryCategoryOrder() const {
  return invCatOrder();
  }

Camera* Gothic::sessionCamera(GameSession& session) {
  return &session.camera();
  }

GameRules* Gothic::sessionRules(GameSession& session) {
  return session.rules();
  }

GameScript* Gothic::sessionScript(GameSession& session) {
  return session.script();
  }

uint64_t Gothic::sessionTickCount(GameSession& session) const {
  return session.tickCount();
  }

const uint64_t* Gothic::sessionTickCountPtr(GameSession& session) const {
  return session.tickCountPtr();
  }

gtime Gothic::sessionTime(GameSession& session) const {
  return session.time();
  }

void Gothic::setSessionTime(GameSession& session, gtime time) {
  session.setTime(time);
  }

void Gothic::changeWorld(GameSession& session, std::string_view world, std::string_view waypoint) {
  session.changeWorld(world,waypoint);
  }

Tempest::SoundEffect Gothic::loadSound(GameSession& session, const Tempest::Sound& sound) {
  return session.loadSound(sound);
  }

Tempest::SoundEffect Gothic::loadSound(GameSession& session, const SoundFx& sound, bool& looped) {
  return session.loadSound(sound,looped);
  }

void Gothic::updateListenerPos(GameSession& session, const Camera::ListenerPos& position) {
  session.updateListenerPos(position);
  }

modkit::IdGenerator* Gothic::sessionModIds(GameSession& session) {
  return &session.modIdGenerator();
  }

modkit::ContentRegistry* Gothic::sessionContentRegistry(GameSession& session) {
  return &session.contentRegistry();
  }

const modkit::ContentRegistry* Gothic::sessionContentRegistry(const GameSession& session) const {
  return &session.contentRegistry();
  }

modkit::ModHost* Gothic::sessionModHost(GameSession& session) {
  return &session.modHost();
  }

const modkit::ModHost* Gothic::sessionModHost(const GameSession& session) const {
  return &session.modHost();
  }

void Gothic::openCraftingMenu(Npc& player, Interactive& station) {
  onOpenCrafting(player, station);
  }

bool Gothic::openInventory(Npc& player, Interactive& container) {
  if(!openInventoryFn)
    return false;
  openInventoryFn(player, container);
  return true;
  }

bool Gothic::ransackInventory(Npc& player, Npc& other) {
  if(!ransackInventoryFn)
    return false;
  return ransackInventoryFn(player, other);
  }

void Gothic::closeInventory() {
  if(closeInventoryFn)
    closeInventoryFn();
  }

void Gothic::notifyBenchmarkFinished() {
  onBenchmarkFinished();
  }

void Gothic::syncModQuest(GameSession& session, const modkit::QuestRuntimeState& quest, std::string_view newEntry) {
  if(auto* sc = session.script())
    sc->syncModQuest(quest, newEntry);
  else if(auto* r = session.rules())
    r->syncModQuest(quest, newEntry);
  }

bool Gothic::setModNpcRoutine(GameSession& session, Npc& npc, std::string_view routineName) {
  if(auto* r = session.rules())
    return r->exchangeNpcRoutine(npc, routineName);
  return false;
  }

void Gothic::emitModFact(const modkit::ModFact& fact) {
  onModFact(fact);
  }

void Gothic::emitModCatalogChanged() {
  onModCatalogChanged();
  }

void Gothic::showModPanel(const modkit::PanelSpec& spec) {
  onShowModPanel(spec);
  }

void Gothic::closeModPanel() {
  onCloseModPanel();
  }

void Gothic::setModHud(const modkit::HudWidgetSpec& spec) {
  onSetModHud(spec);
  }

void Gothic::removeModHud(std::string_view hudId) {
  onRemoveModHud(hudId);
  }

void Gothic::clearModHud(std::string_view modId) {
  onClearModHud(modId);
  }

GameHost::ParticleNameCheck Gothic::particleNameCheck() {
  return ParticleContent::nameChecker(Resources::extraContentDirs());
  }

World* Gothic::activeWorld() const {
  return game ? game->world() : nullptr;
  }

const modkit::ModHost* Gothic::activeModHost() const {
  return game ? &game->modHost() : nullptr;
  }

IStoryScriptHost* Gothic::sessionStoryHost(GameSession& session) {
  if(auto* sc = session.script())
    return sc;
  return session.rules() ? session.rules()->storyHost() : nullptr;
  }

IStoryScriptHost* Gothic::activeStoryHost() const {
  if(!game)
    return nullptr;
  if(auto* sc = game->script())
    return sc;
  return game->rules() ? game->rules()->storyHost() : nullptr;
  }

uint64_t Gothic::sessionTickCount() const {
  return game ? game->tickCount() : 0;
  }

uint32_t Gothic::remapSavedItemId(uint32_t id) const {
  return game ? game->remapSavedItemId(id) : id;
  }

uint32_t Gothic::remapSavedNpcId(uint32_t id) const {
  return game ? game->remapSavedNpcId(id) : id;
  }

std::vector<::DlgChoice> Gothic::updateDialogChoices(const ::DlgChoice& dlg, Npc& player, Npc& npc) {
  return updateDialog(dlg, player, npc);
  }

DlgExecResult Gothic::execDialogChoice(const ::DlgChoice& dlg, Npc& player, Npc& npc) {
  return dialogExec(dlg, player, npc);
  }

std::string_view Gothic::defaultUiLocale() const noexcept {
  if(const auto* catalog = baseNativeCatalog()) {
    if(catalog->profile == &NativeBaseCatalog::polish)
      return "pl";
    return "ru";
    }
  return "default";
  }

const NativeBaseCatalog::Profile* Gothic::saveGameProfile() const noexcept {
  return isStandaloneGame() ? nullptr : &baseStockProfile();
  }

const std::vector<std::string>* Gothic::stockStringTable(std::string_view name) const noexcept {
  const auto* catalog = baseNativeCatalog();
  if(catalog == nullptr)
    return nullptr;
  const auto* constant = NativeBaseCatalog::findConstant(*catalog, name);
  return constant ? std::get_if<std::vector<std::string>>(&constant->values) : nullptr;
  }

void Gothic::exitGameSession() {
  if(game)
    game->exitSession();
  }

Tempest::SoundEffect Gothic::loadSessionSound(std::unique_ptr<Tempest::SoundProducer>&& src) {
  if(!game)
    return {};
  return game->loadSound(std::move(src));
  }
