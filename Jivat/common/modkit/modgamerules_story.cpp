#include "modgamerules.h"
#include "modgamerules_internal.h"
#include "modkit_text.h"
#include "rpg_herocontrols.h"
#include "rpg_story_programs.h"

#include "game/gamehost.h"
#include "game/serialize.h"
#include "game/storyscripthost.h"
#include "resources.h"
#include "settings.h"
#include "utils/ascii.h"
#include "utils/utf8.h"
#include "world/aiqueue.h"
#include "world/npcactivityprobe.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <sstream>

namespace modkit {

namespace {

bool endsWithCi(std::string_view text, std::string_view ext) {
  if(text.size() < ext.size())
    return false;
  const size_t off = text.size() - ext.size();
  for(size_t i = 0; i < ext.size(); ++i) {
    if(std::tolower(static_cast<unsigned char>(text[off + i])) != ext[i])
      return false;
    }
  return true;
  }

std::string resolveModAudioCue(std::string_view text) {
  if(text.empty())
    return {};
  if(endsWithCi(text, ".wav") || endsWithCi(text, ".ogg"))
    return std::string(text);
  return std::string(text) + ".WAV";
  }

} // namespace

void ModGameRules::skipImportantInfos(Npc& npc, Npc& player) {
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->skipImportantInfos(npc, player);
  }

AiOuputPipe* ModGameRules::openAiOuput() { return nullPipe.get(); }
AiOuputPipe* ModGameRules::openDlgOuput(Npc& player, Npc& npc) {
  AiOuputPipe* pipe = player.isPlayer()
                          ? GameHost::inst().openDlgOuput(player, npc)
                          : GameHost::inst().openDlgOuput(npc, player);
  return pipe != nullptr ? pipe : nullPipe.get();
  }

auto ModGameRules::dialogChoices(std::shared_ptr<NpcRecord> self, std::shared_ptr<NpcRecord> npc,
                                 const std::vector<uint32_t>& except, bool includeImp) -> std::vector<DlgChoice> {
  if(!self || !npc)
    return {};
  Npc* plObj  = findNpc(self.get());
  Npc* npcObj = findNpc(npc.get());
  for(int important = includeImp ? 1 : 0; important >= 0; --important) {
    std::vector<DlgChoice> choices;
    if(storyProgramRunner && storyProgramRunner->isLoaded())
      choices = storyProgramRunner->collectStockDialogChoices(self, npc, except, important != 0);
    if(dialogChoicesFn && plObj != nullptr && npcObj != nullptr) {
      auto modChoices = dialogChoicesFn(*plObj, *npcObj, important != 0);
      choices.insert(choices.end(), std::make_move_iterator(modChoices.begin()),
                     std::make_move_iterator(modChoices.end()));
      }
    if(!choices.empty()) {
      std::stable_sort(choices.begin(), choices.end(), [](const DlgChoice& a, const DlgChoice& b) {
        return a.sort < b.sort;
        });
      return choices;
      }
    }
  return {};
  }

std::string_view ModGameRules::messageFromSvm(std::string_view id, int voice) const {
  return storyRuntime.resolveSvm(id, voice);
  }
std::string_view ModGameRules::messageByName(std::string_view id) const {
  static constexpr char kEmptyString[] = "";
  std::string_view msg;
  uint32_t         time = 0;
  if(GameHost::inst().externalMessageFn && GameHost::inst().externalMessageFn(id, msg, time))
    return msg;
  const std::string upper = normalizeSymbol(id);
  if(removedStringKeys.contains(upper))
    return std::string_view(kEmptyString, 0);
  if(const auto it = patchedOuStringKeys.find(upper); it != patchedOuStringKeys.end() && registry != nullptr) {
    if(const auto* entry = registry->findString(it->second); entry != nullptr && entry->disabled)
      return std::string_view(kEmptyString, 0);
    }
  return storyRuntime.resolveString(id);
  }
std::string ModGameRules::resolveOutputAudioCue(std::string_view id) const {
  if(id.empty())
    return {};
  const std::string upper = normalizeSymbol(id);
  if(removedStringKeys.contains(upper))
    return {};
  if(registry != nullptr) {
    const StringEntryDef* entry = registry->findString(id);
    if(entry == nullptr) {
      if(const auto it = patchedOuStringKeys.find(upper); it != patchedOuStringKeys.end())
        entry = registry->findString(it->second);
      }
    if(entry == nullptr) {
      std::string lower("base_gothic:");
      lower.reserve(lower.size() + id.size());
      for(char c : id)
        lower.push_back(char(std::tolower(static_cast<unsigned char>(c))));
      entry = registry->findString(lower);
      }
    if(entry != nullptr) {
      if(entry->disabled)
        return {};
      if(!entry->audio.empty())
        return resolveModAudioCue(entry->audio);
      }
    }
  return resolveModAudioCue(id);
  }

uint32_t ModGameRules::messageTime(std::string_view id) const {
  std::string_view msg;
  uint32_t         extTime = 0;
  if(GameHost::inst().externalMessageFn && GameHost::inst().externalMessageFn(id, msg, extTime))
    return extTime > 0 ? extTime : 1500u;
  if(id.empty())
    return 0;

  const std::string upper = normalizeSymbol(id);
  if(removedStringKeys.contains(upper))
    return 0;

  std::string key(id);
  if(auto it = msgTimings.find(key); it != msgTimings.end())
    return it->second;

  uint32_t time = 0;
  const std::string audioCue = resolveOutputAudioCue(id);
  if(audioCue.empty()) {
    msgTimings.emplace(std::move(key), 0u);
    return 0;
    }
  {
    const uint64_t length = Resources::loadSpeech(audioCue, false)->sound.timeLength();
    if(length > 0)
      time = uint32_t(length);
    }
  if(time == 0) {
    const std::string_view txt = messageByName(id);
    if(!txt.empty()) {
      time = uint32_t(float(GothicText::count(txt)) * viewTimePerChar);
      time = std::min(time, 16000u);
      } else {
      time = 1500u;
      }
    }
  msgTimings.emplace(std::move(key), time);
  return time;
  }

std::string_view ModGameRules::uiText(std::string_view key, std::string_view fallback) const {
  if(const std::string_view s = storyRuntime.resolveString(key); !s.empty())
    return s;
  return fallback;
  }

void ModGameRules::emitHeroFeedback(Npc* actor, std::string_view msgKey, std::string_view fallbackMsg,
                                    std::string_view svmKey, bool gesture) {
  GameHost::inst().emitPrint(uiText(msgKey, fallbackMsg));
  if(actor != nullptr) {
    if(gesture)
      actor->aiPush(AiQueue::aiPlayAnim("T_DONTKNOW"));
    if(!svmKey.empty()) {
      const std::string_view line = messageFromSvm(svmKey, actor->handle().voice);
      if(!line.empty())
        actor->aiPush(AiQueue::aiOutputSvmOverlay(*actor, svmKey, 0));
      }
    }
  }

void ModGameRules::printCannotUseError(Npc& npc, int32_t attribute, int32_t value) {
  static constexpr std::string_view captions[] = {
    "PRINT_HITPOINTS_MISSING", "PRINT_HITPOINTS_MAX_MISSING", "PRINT_MANA_MISSING",
    "PRINT_MANA_MAX_MISSING", "PRINT_STRENGTH_MISSING", "PRINT_DEXTERITY_MISSING",
    };
  int32_t current = 0;
  std::string_view reason = uiText("HERO_EQUIP_UNKNOWN_REASON", "attribute");
  if(attribute >= 0 && size_t(attribute) < std::size(captions)) {
    current = npc.attribute(Attribute(attribute));
    reason  = uiText(captions[size_t(attribute)], reason);
    }
  const int32_t missing = std::max(0, value - current);
  if(npc.isPlayer()) {
    const std::string_view suffix = uiText("HERO_EQUIP_ATTRIBUTE_SUFFIX", " ");
    const std::string msg = std::to_string(missing) + std::string(suffix) + std::string(reason);
    GameHost::inst().emitPrint(msg);
    }
  }

void ModGameRules::printCannotCastError(Npc& npc, int32_t playerMagic, int32_t itemMagic) {
  if(!npc.isPlayer())
    return;
  const int32_t missing = std::max(0, itemMagic - playerMagic);
  const std::string_view suffix = uiText("HERO_CAST_CIRCLE_SUFFIX", " ");
  const std::string_view label  = uiText("PRINT_MAGCIRCLES_MISSING", "magic circle(s) missing");
  const std::string msg = std::to_string(missing) + std::string(suffix) + std::string(label);
  GameHost::inst().emitPrint(msg);
  }

void ModGameRules::printCannotBuyError(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_TRADE_NOTENOUGHGOLD", "Not enough gold");
  }
void ModGameRules::printMobMissingItem(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_MISSINGITEM", "Missing required item", "NEEDTHEKEY", true);
  }
void ModGameRules::printMobAnotherIsUsing(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_MOB_ANOTHER_IS_USING", "Object is in use", "DOESNTWORK", true);
  }
void ModGameRules::printMobMissingKey(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_KEYMISSING", "Locked: missing key", "NEEDTHEKEY", true);
  }
void ModGameRules::printMobMissingKeyOrLockpick(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_KEYORLOCKPICKMISSING", "Locked", "NEEDTHEKEY", true);
  }
void ModGameRules::printMobMissingLockpick(Npc& npc) {
  const bool trained = npc.talentSkill(TALENT_PICKLOCK) != 0;
  if(!trained)
    emitHeroFeedback(&npc, "PRINT_NOPICKLOCKTALENT", "No lockpicking skill", "NOPICKLOCKTALENT", true);
  else
    emitHeroFeedback(&npc, "PRINT_PICKLOCKMISSING", "Missing lockpick", "PICKLOCKMISSING", true);
  }
void ModGameRules::printMobTooFar(Npc& npc) {
  emitHeroFeedback(&npc, "PRINT_MOB_TOO_FAR", "Too far away");
  }
void ModGameRules::printNothingToGet() {
  Npc* hero = GameHost::inst().activePlayer();
  const auto& rules = (registry != nullptr) ? registry->rules() : defaultRules;
  const int32_t roll = int32_t(rand(100, hero));
  const auto keys = RpgHeroControls::selectEmptyLootKeys(roll, rules);
  emitHeroFeedback(hero, keys.messageKey, "Nothing to take", keys.svmKey);
  }

uint32_t ModGameRules::rand(uint32_t max, const Npc* actor) {
  if(max == 0)
    return 0;
  auto* stream = &rng;
  if(actor != nullptr && !isolatedRandom.empty()) {
    if(auto it = isolatedRandom.find(actor); it != isolatedRandom.end())
      stream = &it->second;
    }
  const uint32_t result = uint32_t((*stream)() % max);
  if(auto* probe = NpcActivityProbe::instance)
    probe->random(actor, max, result, false);
  return result;
  }

std::string ModGameRules::randomState(const Npc* actor) const {
  const auto* stream = &rng;
  if(actor != nullptr && !isolatedRandom.empty()) {
    if(auto it = isolatedRandom.find(actor); it != isolatedRandom.end())
      stream = &it->second;
    }
  std::ostringstream out;
  out << *stream;
  return out.str();
  }

void ModGameRules::isolateRandom(const Npc& actor, uint32_t seed, uint32_t stream) {
  std::seed_seq sequence{seed, stream, 0x5C21D7u};
  isolatedRandom[&actor].seed(sequence);
  }

void ModGameRules::tick(uint64_t) {}
int ModGameRules::npcDamDiveTime() {
  return (registry != nullptr) ? registry->rules().npcDamDiveTime : 100;
  }
float ModGameRules::tradeValueMultiplier() const {
  return (registry != nullptr && registry->hasCustomRules()) ? registry->rules().trade.sellMultiplier : 0.3f;
  }
float ModGameRules::tradeBuyMultiplier() const {
  return (registry != nullptr && registry->hasCustomRules()) ? registry->rules().trade.buyMultiplier : 1.0f;
  }

int ModGameRules::playerHotKeyScreenMap(Npc& player) {
  if(registry == nullptr)
    return 0;
  if(playerMapInstance > 0 && player.itemCount(uint32_t(playerMapInstance)) == 0)
    playerMapInstance = 0;
  int32_t chosen = playerMapInstance;
  if(chosen > 0) {
    if(const auto* arch = registry->findItemByRuntimeId(uint32_t(chosen));
       arch != nullptr && arch->effects.mapPreset.has_value() && !arch->effects.mapPreset->worldId.empty()) {
      if(!detail::asciiContainsLower(player.world().storyWorld(), arch->effects.mapPreset->worldId))
        chosen = 0;
      }
    }
  if(chosen <= 0) {
    chosen = ItemEffectRuntime::openMap(player, *registry, mapSink);
    if(chosen > 0)
      playerMapInstance = chosen;
    } else if(const auto* arch = registry->findItemByRuntimeId(uint32_t(chosen));
              arch != nullptr && mapSink) {
    mapSink(player, *arch);
    } else {
    player.useItem(size_t(chosen));
    }
  return chosen;
  }

bool ModGameRules::startHotkeyPotion(Npc& pl, bool mana) {
  if(registry == nullptr)
    return false;
  return RpgHeroControls::startAnimatedHotkeyPotion(pl, mana, *registry);
  }

bool ModGameRules::useInstantHotkeyPotion(Npc& pl, bool mana, std::string_view emptyKey, std::string_view fullKey) {
  if(registry == nullptr)
    return false;
  return RpgHeroControls::useInstantHotkeyPotion(
    pl, mana, *registry, itemRuntime, makeEffectEnv(pl.world()),
    uiText(emptyKey, mana ? "No mana potion" : "No health potion"),
    uiText(fullKey,  mana ? "Mana is already full" : "Health is already full"),
    [](std::string_view msg) { GameHost::inst().emitPrint(msg); },
    [](std::string_view sfx) { GameHost::inst().emitGlobalSound(sfx); });
  }

void ModGameRules::playerHotLamePotion(Npc& player) {
  if(Settings::exists() && Settings::has("GAME", "usePotionKeys") && Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  const bool animated = Settings::physicsFlags().meleeHealInterrupt &&
                        registry != nullptr &&
                        (registry->rules().combatFormula.useLegacyHitScaling || registry->rules().combatFormula.mode == "gothic2") &&
                        !player.bodyVisual().empty();
  if(animated && startHotkeyPotion(player, true))
    return;
  if(player.isDown())
    return;
  const int32_t missing = player.attribute(ATR_MANAMAX) - player.attribute(ATR_MANA);
  if(animated) {
    if(registry != nullptr && !registry->hotkeyItems("mana").empty()) {
      GameHost::inst().emitPrint(uiText(missing <= 0 ? "HERO_MANA_POTION_FULL" : "HERO_MANA_POTION_MISSING",
                                        missing <= 0 ? "Mana is already full" : "No mana potion"));
      return;
      }
    } else if(useInstantHotkeyPotion(player, true, "HERO_MANA_POTION_MISSING", "HERO_MANA_POTION_FULL")) {
    return;
    }
  if(registry != nullptr)
    ItemEffectRuntime::pickHotkeyPotion(player, "mana", *registry);
  }

void ModGameRules::playerHotLameHeal(Npc& player) {
  if(Settings::exists() && Settings::has("GAME", "usePotionKeys") && Settings::getI("GAME", "usePotionKeys") == 0)
    return;
  const bool animated = Settings::physicsFlags().meleeHealInterrupt &&
                        registry != nullptr &&
                        (registry->rules().combatFormula.useLegacyHitScaling || registry->rules().combatFormula.mode == "gothic2") &&
                        !player.bodyVisual().empty();
  if(animated && startHotkeyPotion(player, false))
    return;
  if(player.isDown())
    return;
  const int32_t missing = player.attribute(ATR_HITPOINTSMAX) - player.attribute(ATR_HITPOINTS);
  if(animated) {
    if(registry != nullptr && !registry->hotkeyItems("hp").empty()) {
      GameHost::inst().emitPrint(uiText(missing <= 0 ? "HERO_HEALTH_POTION_FULL" : "HERO_HEALTH_POTION_MISSING",
                                        missing <= 0 ? "Health is already full" : "No health potion"));
      return;
      }
    } else if(useInstantHotkeyPotion(player, false, "HERO_HEALTH_POTION_MISSING", "HERO_HEALTH_POTION_FULL")) {
    return;
    }
  if(registry != nullptr)
    ItemEffectRuntime::pickHotkeyPotion(player, "hp", *registry);
  }

void ModGameRules::onWldItemRemoved(const Item&) {}
void ModGameRules::fixNpcPosition(Npc& npc, float angle, float distanceBias) {
  fixNpcFloorPosition(npc.world(), npc, angle, distanceBias);
  }
void ModGameRules::startupFloorForget(Npc& npc) {
  floorDefer.forget(npc);
  }
void ModGameRules::startupFloorBeforeResetMove(Npc& npc, const Tempest::Vec3& destination) {
  floorDefer.beforeResetMove(npc, destination);
  }
void ModGameRules::startupFloorBeforeKeep(Npc& npc) {
  floorDefer.beforeKeep(npc);
  }
std::array<int32_t, 3> ModGameRules::storyNpcTypes() {
  if(registry != nullptr && registry->rulesPatched())
    return registry->rules().storyNpcTypes;
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    return {
      storyProgramRunner->globalInt("NPCTYPE_MAIN").value_or(1),
      storyProgramRunner->globalInt("NPCTYPE_OCMAIN").value_or(4),
      storyProgramRunner->globalInt("NPCTYPE_BL_MAIN").value_or(7),
      };
    }
  return (registry != nullptr) ? registry->rules().storyNpcTypes : std::array<int32_t, 3>{0, 2, 3};
  }
size_t ModGameRules::scriptStatePayloadSize() const { return 0; }

RpgStoryProgramRunner& ModGameRules::ensureStoryPrograms() {
  if(!storyProgramRunner)
    storyProgramRunner = std::make_unique<RpgStoryProgramRunner>(*this);
  return *storyProgramRunner;
  }

namespace {

std::string_view dialogNamespace(const ContentRegistry* registry, std::string_view game) {
  if(registry)
    return registry->activeGameNamespace();
  return game.empty() ? std::string_view("base_gothic") : game;
  }

std::string_view dialogKey(std::string_view lower, std::string_view game) {
  const auto ns = ContentRegistry::namespaceOf(lower);
  if(!ns.empty() && (ns == game || (game == "base_gothic" && ns == "gothic")))
    lower.remove_prefix(ns.size() + 1);
  return lower;
  }

} // namespace

bool ModGameRules::hasKnownDialog(std::string_view dialogId) const {
  if(dialogId.empty())
    return false;
  if(knownDialogs.contains(dialogId))
    return true;
  const auto game = dialogNamespace(contentRegistry(), config.gameId);
  // Avoid allocating on hot dialog filters.
  char buf[256];
  if(dialogId.size() <= sizeof(buf)) {
    for(size_t i = 0; i < dialogId.size(); ++i)
      buf[i] = GothicText::asciiLower(dialogId[i]);
    return knownDialogsBareLower.contains(dialogKey({buf, dialogId.size()}, game));
    }
  return knownDialogsBareLower.contains(dialogKey(detail::toLowerAscii(dialogId), game));
  }

void ModGameRules::markKnownDialog(std::string_view dialogId) {
  if(dialogId.empty())
    return;
  knownDialogs.emplace(dialogId);
  const auto game = dialogNamespace(contentRegistry(), config.gameId);
  const auto lower = detail::toLowerAscii(dialogId);
  if(lower.find(':') == std::string::npos)
    knownDialogs.emplace(std::string(game) + ":" + lower);
  knownDialogsBareLower.emplace(dialogKey(lower, game));
  }

IStoryScriptHost* ModGameRules::declarativeStoryHost() {
  if(!standaloneStoryHost)
    standaloneStoryHost = makeStandaloneStoryHost(*this);
  return standaloneStoryHost.get();
  }

const IStoryScriptHost* ModGameRules::declarativeStoryHost() const {
  if(!standaloneStoryHost)
    standaloneStoryHost = makeStandaloneStoryHost(const_cast<ModGameRules&>(*this));
  return standaloneStoryHost.get();
  }

int32_t ModGameRules::storyChapterValue() const {
  if(storyProgramRunner && storyProgramRunner->isLoaded() && !storyProgramRunner->bindings().chapterGlobal.empty()) {
    if(const auto value = storyProgramRunner->globalInt(storyProgramRunner->bindings().chapterGlobal); value && *value > 0)
      return *value;
    }
  return storyRuntime.currentChapter();
  }

void ModGameRules::savePerc(Serialize& fout) const {
  fout.write(uint32_t(PERC_Count));
  for(size_t i = 0; i < PERC_Count; ++i)
    fout.write(perRanges.range[i]);
  }

void ModGameRules::loadPerc(Serialize& fin) {
  uint32_t count = 0;
  fin.read(count);
  if(count != PERC_Count)
    return;
  for(size_t i = 0; i < PERC_Count; ++i)
    fin.read(perRanges.range[i]);
  }

void ModGameRules::saveQuests(Serialize& fout) {
  storyRuntime.questLog().save(fout);
  if(storyProgramRunner && storyProgramRunner->isLoaded())
    storyProgramRunner->saveKnownDialogs(fout);
  else
    fout.write(uint32_t(0));
  fout.write(guildTable.attitudes());
  }

void ModGameRules::loadQuests(Serialize& fin) {
  storyRuntime.questLog().load(fin);
  if(storyProgramRunner && storyProgramRunner->isLoaded()) {
    storyProgramRunner->loadKnownDialogs(fin);
    } else {
    uint32_t sz = 0;
    fin.read(sz);
    for(uint32_t i = 0; i < sz; ++i) {
      uint32_t f = 0, s = 0;
      fin.read(f, s);
      }
    }
  std::vector<int32_t> savedAtts;
  fin.read(savedAtts);
  if(!savedAtts.empty())
    guildTable.reconcileLoadedAttitudes(savedAtts);
  }

void ModGameRules::saveEffectState(Serialize& fout) const {
  itemRuntime.save(fout);
  }

void ModGameRules::loadEffectState(Serialize& fin) {
  itemRuntime.load(fin);
  }

std::string_view dialogNpcSymbol(Npc& npc) {
  auto& world = npc.world();
  if(auto* rules = dynamic_cast<ModGameRules*>(&world.rules())) {
    const auto resident = uint32_t(npc.instanceSymbol());
    const auto owner = rules->dialogOwner(resident);
    if(owner != resident)
      return rules->symbolName(owner);
    }
  return world.npcSymbolName(&npc);
  }

void ModGameRules::setDialogOwner(uint32_t resident, uint32_t variant) {
  if(resident == variant)
    regionalDialogOwners.erase(resident);
  else
    regionalDialogOwners[resident] = variant;
  }

uint32_t ModGameRules::dialogOwner(uint32_t resident) const {
  const auto it = regionalDialogOwners.find(resident);
  return it == regionalDialogOwners.end() ? resident : it->second;
  }

void ModGameRules::saveRulesState(Serialize& fout) const {
  const uint32_t kVersion = regionalDialogOwners.empty() ? 1u : 2u;
  fout.write(kVersion);
  fout.write(uint32_t(PERC_Count));
  for(size_t i = 0; i < PERC_Count; ++i)
    fout.write(perRanges.range[i]);
  const auto& atts = guildTable.attitudes();
  fout.write(uint32_t(atts.size()));
  for(int32_t v : atts)
    fout.write(v);
  fout.write(playerMapInstance);
  fout.write(uint32_t(knownDialogs.size()));
  std::vector<std::string> sorted(knownDialogs.begin(), knownDialogs.end());
  std::sort(sorted.begin(), sorted.end());
  for(const auto& d : sorted)
    fout.write(d);
  if(kVersion >= 2u) {
    fout.write(uint32_t(regionalDialogOwners.size()));
    for(const auto& [resident, variant] : regionalDialogOwners)
      fout.write(resident, variant);
    }
  }

void ModGameRules::loadRulesState(Serialize& fin) {
  uint32_t version = 0;
  fin.read(version);
  regionalDialogOwners.clear();
  if(version != 1u && version != 2u)
    return;
  uint32_t percCount = 0;
  fin.read(percCount);
  for(uint32_t i = 0; i < percCount; ++i) {
    int32_t v = 0;
    fin.read(v);
    if(i < PERC_Count)
      perRanges.range[i] = v;
    }
  uint32_t attCount = 0;
  fin.read(attCount);
  std::vector<int32_t> savedAtts(attCount);
  for(uint32_t i = 0; i < attCount; ++i)
    fin.read(savedAtts[i]);
  if(!savedAtts.empty())
    guildTable.reconcileLoadedAttitudes(savedAtts);
  fin.read(playerMapInstance);
  if(playerMapInstance > 0 && config.remapSavedItemId) {
    const uint32_t mapped = config.remapSavedItemId(uint32_t(playerMapInstance));
    playerMapInstance = (mapped == uint32_t(-1)) ? 0 : int32_t(mapped);
    }
  uint32_t dlgCount = 0;
  fin.read(dlgCount);
  knownDialogs.clear();
  knownDialogsBareLower.clear();
  for(uint32_t i = 0; i < dlgCount; ++i) {
    std::string d;
    fin.read(d);
    if(!d.empty()) {
      const auto game = dialogNamespace(contentRegistry(), config.gameId);
      knownDialogsBareLower.emplace(dialogKey(detail::toLowerAscii(d), game));
      knownDialogs.insert(std::move(d));
      }
    }
  if(version >= 2u) {
    uint32_t count = 0;
    fin.read(count);
    for(uint32_t i = 0; i < count; ++i) {
      uint32_t resident = 0, variant = 0;
      fin.read(resident, variant);
      if(config.remapSavedNpcId) {
        resident = config.remapSavedNpcId(resident);
        variant = config.remapSavedNpcId(variant);
        }
      if(resident != UINT32_MAX && variant != UINT32_MAX)
        setDialogOwner(resident, variant);
      }
    }
  }

} // namespace modkit
