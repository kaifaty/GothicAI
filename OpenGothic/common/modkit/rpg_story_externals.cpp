#include "rpg_story_programs.h"

#include "contentregistry.h"
#include "modgamerules.h"
#include "modhost.h"
#include "rpg_combat_fsm.h"
#include "rpg_perceptions.h"
#include "rpg_rules.h"
#include "rpg_story.h"
#include "worldadapter.h"

#include "game/gamehost.h"
#include "game/npcactivityhost.h"
#include "game/rpgvocabulary.h"
#include "gameservices.h"
#include "graphics/effect.h"
#include "resources.h"
#include "utils/ascii.h"
#include "world/objects/interactive.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/objects/sound.h"
#include "world/triggers/abstracttrigger.h"
#include "world/world.h"

#include <Tempest/Log>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace modkit {

namespace {

using ActorPtr = std::shared_ptr<NpcInstance>;
using ItemPtr  = std::shared_ptr<ItemInstance>;
using InstPtr  = std::shared_ptr<RecordInstance>;

constexpr int32_t kGilNone = 0;

std::string upperAscii(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for(char c : s)
    out.push_back(GothicText::asciiUpper(c));
  return out;
  }

ActorPtr npcHandle(Npc* npc) {
  if(npc == nullptr || !npc->handlePtr())
    return nullptr;
  return std::static_pointer_cast<NpcInstance>(npc->handlePtr());
  }

ItemPtr itemHandle(Item* item) {
  if(item == nullptr || !item->handlePtr())
    return nullptr;
  return std::static_pointer_cast<ItemInstance>(item->handlePtr());
  }

} // namespace

void RpgStoryProgramRunner::registerBuiltinExternals() {
  const auto bindExt = [this](std::string_view name, auto fn) {
    nativeExternals.insert_or_assign(storygraph::nativeOperationName(name),
                                     storygraph::makeNativeExternal(std::function{std::move(fn)}));
    };
  const auto bindInt = [this](std::string_view name, auto fn) {
    nativeExternals.insert_or_assign(storygraph::nativeOperationName(name),
                                     storygraph::makeNativeInternal(std::function{std::move(fn)}));
    };

  // --- Pure utility / string / math externals ---
  bindExt("concatstrings", [](std::string_view a, std::string_view b) {
    std::string out;
    out.reserve(a.size() + b.size());
    out.append(a);
    out.append(b);
    return out;
    });
  bindExt("inttostring",   [](int i) { return std::to_string(i); });
  bindExt("floattostring", [](float f) { return std::to_string(f); });
  bindExt("inttofloat",    [](int i) { return static_cast<float>(i); });
  bindExt("floattoint",    [](float f) { return static_cast<int>(f); });
  bindExt("hlp_strcmp",    [](std::string_view a, std::string_view b) { return a == b; });
  bindExt("hlp_random",    [this](int max) { return int(rules.rand(uint32_t(std::max(1, max)))); });

  // --- Helper / instance lookup externals ---
  bindExt("hlp_getinstanceid", [](InstPtr inst) {
    return inst == nullptr ? -1 : int(inst->symbol_index());
    });
  bindExt("hlp_isvalidnpc", [this](ActorPtr ref) {
    return resolveNpc(ref) != nullptr;
    });
  bindExt("hlp_isvaliditem", [this](ItemPtr ref) {
    return resolveItem(ref) != nullptr;
    });
  bindExt("hlp_isitem", [this](ItemPtr ref, int sym) {
    auto* itm = resolveItem(ref);
    return itm != nullptr && int(itm->clsId()) == sym;
    });
  bindExt("hlp_getnpc", [this](int sym) -> ActorPtr {
    if(sym <= 0)
      return nullptr;
    return npcHandle(findNpcById(uint32_t(sym)));
    });

  // --- Print / UI / chapter / video / document externals ---
  bindExt("print", [](std::string_view msg) { GameHost::inst().emitPrint(msg); });
  bindExt("printscreen", [](std::string_view msg, int x, int y, std::string_view font, int sec) {
    GameHost::inst().emitPrintScreen(msg, x, y, sec, Resources::font(font, Resources::FontType::Normal, 1.0));
    return true;
    });
  bindExt("printdialog", [](int, std::string_view msg, int x, int y, std::string_view font, int sec) {
    GameHost::inst().emitPrintScreen(msg, x, y, sec, Resources::font(font, Resources::FontType::Normal, 1.0));
    return true;
    });
  bindExt("printdebug",       [](std::string_view) {});
  bindExt("printdebugch",     [](int, std::string_view) {});
  bindExt("printdebuginst",   [](std::string_view) {});
  bindExt("printdebuginstch", [](int, std::string_view) {});
  bindExt("introducechapter", [this](std::string_view title, std::string_view subtitle,
                                     std::string_view img, std::string_view snd, int timeMs) {
    if(auto ch = globalInt("KAPITEL")) {
      if(auto* store = rules.modStateStore())
        RpgStoryRuntime::setChapter(*store, *ch);
      }
    GameHost::inst().introduceChapter(title, subtitle, img, snd, timeMs);
    });
  bindExt("playvideo", [](std::string_view name) {
    GameHost::inst().emitVideo(name, false);
    return true;
    });
  bindExt("playvideoex", [](std::string_view name, bool screenBlend, bool) {
    GameHost::inst().emitVideo(name, screenBlend);
    return true;
    });
  bindExt("exitsession", []() { GameHost::inst().exitGameSession(); });
  bindExt("exitgame",    []() { GameHost::inst().exitGameSession(); });
  bindExt("game_initgerman",  []() { return true; });
  bindExt("game_initenglish", []() { return true; });

  // Lightweight document builder backed by ModGameRules::openModDocument,
  // preserving document-wide defaults when scripts pass a negative page index (-1).
  struct DocPageBuilder final {
    DocumentPageSpec spec;
    bool             hasTexture = false;
    bool             hasFont    = false;
    bool             hasMargins = false;
    };
  struct DocBuilder final {
    DocumentOpenSpec            spec;
    DocPageBuilder              defaults;
    std::vector<DocPageBuilder> pages;
    };
  auto docs = std::make_shared<std::unordered_map<int, DocBuilder>>();
  auto nextDocId = std::make_shared<int>(1);
  bindExt("doc_create", [docs, nextDocId]() {
    const int id = (*nextDocId)++;
    (*docs)[id] = DocBuilder{};
    return id;
    });
  bindExt("doc_createmap", [docs, nextDocId]() {
    const int id = (*nextDocId)++;
    DocBuilder builder;
    builder.spec.isMap = true;
    (*docs)[id] = std::move(builder);
    return id;
    });
  bindExt("doc_setpages", [docs](int handle, int count) {
    if(auto it = docs->find(handle); it != docs->end() && count > 0)
      it->second.pages.resize(size_t(count));
    });
  bindExt("doc_setpage", [docs](int handle, int page, std::string_view img, int scale) {
    auto it = docs->find(handle);
    if(it == docs->end())
      return;
    if(page < 0) {
      it->second.defaults.spec.texture = std::string(img);
      it->second.defaults.spec.scale   = scale;
      it->second.defaults.hasTexture   = true;
      return;
      }
    if(size_t(page) >= it->second.pages.size())
      it->second.pages.resize(size_t(page) + 1);
    it->second.pages[size_t(page)].spec.texture = std::string(img);
    it->second.pages[size_t(page)].spec.scale   = scale;
    it->second.pages[size_t(page)].hasTexture   = true;
    });
  bindExt("doc_printline", [docs](int handle, int page, std::string_view text) {
    auto it = docs->find(handle);
    if(it == docs->end() || page < 0 || size_t(page) >= it->second.pages.size())
      return;
    it->second.pages[size_t(page)].spec.lines.push_back(std::string(text));
    });
  bindExt("doc_printlines", [docs](int handle, int page, std::string_view text) {
    auto it = docs->find(handle);
    if(it == docs->end() || page < 0 || size_t(page) >= it->second.pages.size())
      return;
    it->second.pages[size_t(page)].spec.lines.push_back(std::string(text));
    });
  bindExt("doc_setmargins", [docs](int handle, int page, int left, int top, int right, int bottom, int) {
    auto it = docs->find(handle);
    if(it == docs->end())
      return;
    if(page < 0) {
      it->second.defaults.spec.margins = {left, top, right, bottom};
      it->second.defaults.hasMargins   = true;
      return;
      }
    if(size_t(page) >= it->second.pages.size())
      return;
    it->second.pages[size_t(page)].spec.margins = {left, top, right, bottom};
    it->second.pages[size_t(page)].hasMargins   = true;
    });
  bindExt("doc_setfont", [docs](int handle, int page, std::string_view font) {
    auto it = docs->find(handle);
    if(it == docs->end())
      return;
    if(page < 0) {
      it->second.defaults.spec.font = std::string(font);
      it->second.defaults.hasFont   = true;
      return;
      }
    if(size_t(page) >= it->second.pages.size())
      return;
    it->second.pages[size_t(page)].spec.font = std::string(font);
    it->second.pages[size_t(page)].hasFont   = true;
    });
  bindExt("doc_setlevel", [docs](int handle, std::string_view level) {
    if(auto it = docs->find(handle); it != docs->end())
      it->second.spec.level = std::string(level);
    });
  bindExt("doc_setlevelcoords", [docs](int handle, int l, int t, int r, int b) {
    if(auto it = docs->find(handle); it != docs->end())
      it->second.spec.levelCoords = {l, t, r, b};
    });
  bindExt("doc_show", [this, docs](int handle) {
    auto it = docs->find(handle);
    if(it == docs->end())
      return;
    DocumentOpenSpec out = it->second.spec;
    out.pages.clear();
    out.pages.reserve(it->second.pages.size());
    const auto& def = it->second.defaults;
    for(const auto& pg : it->second.pages) {
      DocumentPageSpec resolved = pg.spec;
      if(!pg.hasTexture && def.hasTexture) {
        resolved.texture = def.spec.texture;
        resolved.scale   = def.spec.scale;
        }
      if(!pg.hasFont && def.hasFont)
        resolved.font = def.spec.font;
      if(!pg.hasMargins && def.hasMargins)
        resolved.margins = def.spec.margins;
      out.pages.push_back(std::move(resolved));
      }
    Npc* actor = nullptr;
    if(auto* wrld = activeWorld())
      actor = wrld->player();
    docs->erase(it);
    if(actor != nullptr)
      rules.openModDocument(*actor, out);
    });

  // --- World externals ---
  bindExt("wld_settime", [this](int h, int m) {
    if(auto* wrld = activeWorld())
      wrld->setDayTime(h, m);
    });
  bindExt("wld_getday", [this]() {
    auto* wrld = activeWorld();
    return wrld != nullptr ? int(wrld->time().day()) : 0;
    });
  bindExt("wld_istime", [this](int h0, int m0, int h1, int m1) {
    auto* wrld = activeWorld();
    if(wrld == nullptr)
      return false;
    gtime begin{h0, m0}, end{h1, m1};
    gtime now = wrld->time();
    now = gtime(0, now.hour(), now.minute());
    if(begin <= end)
      return begin <= now && now < end;
    return now < end || begin <= now;
    });
  bindExt("wld_insertnpc", [this](int npcInst, std::string_view wp) {
    auto* wrld = activeWorld();
    if(wrld == nullptr || npcInst <= 0)
      return;
    if(const auto* reg = rules.contentRegistry()) {
      if(const auto* arch = reg->findNpcByRuntimeId(uint32_t(npcInst)); arch != nullptr && arch->disabled)
        return;
      }
    auto* npc = wrld->addNpc(size_t(npcInst), wp);
    if(npc != nullptr)
      rules.fixNpcPosition(*npc, 0.f, 150.f);
    });
  bindExt("wld_removenpc", [this](int npcInst) {
    auto* wrld = activeWorld();
    if(wrld == nullptr || npcInst <= 0)
      return;
    if(auto* npc = findNpcById(uint32_t(npcInst)))
      wrld->removeNpc(*npc);
    });
  bindExt("wld_insertitem", [this](int itemInst, std::string_view wp) {
    auto* wrld = activeWorld();
    if(wrld == nullptr || wp.empty() || itemInst <= 0)
      return;
    if(const auto* reg = rules.contentRegistry(); reg != nullptr && reg->isItemDisabled(uint32_t(itemInst)))
      return;
    wrld->addItem(size_t(itemInst), wp);
    });
  bindExt("wld_playeffect", [this](std::string_view visual, InstPtr srcId, InstPtr dstId,
                                   int effectLevel, int damage, int damageType, int isProjectile) {
    if(isProjectile != 0 || damageType != 0 || damage != 0 || effectLevel != 0)
      return;
    auto* gs   = GameServices::tryInst();
    auto* wrld = activeWorld();
    if(gs == nullptr || wrld == nullptr)
      return;
    const VisualFx* vfx = gs->loadVisualFx(visual);
    if(vfx == nullptr)
      return;
    auto* srcNpc = resolveNpc(srcId);
    auto* dstNpc = resolveNpc(dstId);
    if(srcNpc != nullptr && dstNpc != nullptr) {
      srcNpc->startEffect(*dstNpc, *vfx);
      return;
      }
    auto* srcItm = resolveItem(srcId);
    auto* dstItm = resolveItem(dstId);
    if(srcItm != nullptr && dstItm != nullptr) {
      Effect e(*vfx, *wrld, srcItm->position());
      e.setActive(true);
      wrld->runEffect(std::move(e));
      }
    });
  bindExt("wld_stopeffect", [this](std::string_view visual) {
    auto* gs   = GameServices::tryInst();
    auto* wrld = activeWorld();
    if(gs == nullptr || wrld == nullptr)
      return;
    if(const VisualFx* vfx = gs->loadVisualFx(visual))
      wrld->stopEffect(*vfx);
    });
  bindExt("wld_getplayerportalguild", [this]() {
    auto* wrld = activeWorld();
    if(wrld == nullptr || wrld->player() == nullptr)
      return int(kGilNone);
    return int(wrld->guildOfRoom(wrld->player()->portalName()));
    });
  bindExt("wld_getformerplayerportalguild", [this]() {
    auto* wrld = activeWorld();
    if(wrld == nullptr || wrld->player() == nullptr)
      return int(kGilNone);
    return int(wrld->guildOfRoom(wrld->player()->formerPortalName()));
    });
  bindExt("wld_setguildattitude", [this](int g1, int att, int g2) {
    rules.guildTableMut().setGuildAttitude(g1, att, g2);
    });
  bindExt("wld_getguildattitude", [this](int g1, int g2) {
    return rules.guildTableRef().getGuildAttitude(g1, g2);
    });
  bindExt("wld_exchangeguildattitudes", [this](std::string_view name) {
    const auto* entry  = NativeBaseCatalog::findConstant(catalog, name);
    const auto* values = entry != nullptr ? std::get_if<std::vector<int32_t>>(&entry->values) : nullptr;
    if(values == nullptr || values->empty())
      return;
    const size_t side = size_t(std::lround(std::sqrt(double(values->size()))));
    if(side > 0 && side * side == values->size())
      rules.guildTableMut().exchangeAttitudes(values->data(), side);
    });
  bindExt("wld_isfpavailable", [this](ActorPtr self, std::string_view name) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(self);
    return wrld != nullptr && npc != nullptr && wrld->findFreePoint(*npc, name) != nullptr;
    });
  bindExt("wld_isnextfpavailable", [this](ActorPtr self, std::string_view name) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(self);
    return wrld != nullptr && npc != nullptr && wrld->findNextFreePoint(*npc, name) != nullptr;
    });
  bindExt("wld_ismobavailable", [this](ActorPtr self, std::string_view name) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(self);
    return wrld != nullptr && npc != nullptr && wrld->availableMob(*npc, name) != nullptr;
    });
  bindExt("wld_setmobroutine", [this](int h, int m, std::string_view name, int st) {
    if(auto* wrld = activeWorld())
      wrld->setMobRoutine(gtime(h, m), name, st);
    });
  bindExt("wld_getmobstate", [this](ActorPtr ref, std::string_view scheme) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    if(wrld == nullptr || npc == nullptr)
      return -1;
    auto* mob = wrld->availableMob(*npc, scheme);
    return mob != nullptr ? std::max(0, mob->stateId()) : -1;
    });
  bindExt("wld_assignroomtoguild", [this](std::string_view name, int g) {
    if(auto* wrld = activeWorld())
      wrld->assignRoomToGuild(name, g);
    });
  bindExt("wld_detectnpc", [this](ActorPtr ref, int inst, int st, int guild) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    if(wrld == nullptr || npc == nullptr)
      return false;
    Npc*  ret  = nullptr;
    float dist = std::numeric_limits<float>::max();
    wrld->detectNpc(npc->position(), float(npc->handle().senses_range), [&](Npc& n) {
      if((inst == -1 || int32_t(n.instanceSymbol()) == inst) &&
         (st == -1 || n.isInState(uint32_t(st))) &&
         (guild == -1 || int32_t(n.guild()) == guild) &&
         &n != npc && !n.isDead()) {
        const float d = n.qDistTo(*npc);
        if(d < dist) {
          ret  = &n;
          dist = d;
          }
        }
      });
    if(ret != nullptr)
      setActor("OTHER", ret);
    return ret != nullptr;
    });
  bindExt("wld_detectnpcex", [this](ActorPtr ref, int inst, int st, int guild, int player) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    if(wrld == nullptr || npc == nullptr)
      return false;
    Npc*  ret  = nullptr;
    float dist = std::numeric_limits<float>::max();
    wrld->detectNpc(npc->position(), float(npc->handle().senses_range), [&](Npc& n) {
      if((inst == -1 || int32_t(n.instanceSymbol()) == inst) &&
         (st == -1 || n.isInState(uint32_t(st))) &&
         (guild == -1 || int32_t(n.guild()) == guild) &&
         &n != npc && !n.isDead() && (player != 0 || !n.isPlayer())) {
        const float d = n.qDistTo(*npc);
        if(d < dist) {
          ret  = &n;
          dist = d;
          }
        }
      });
    if(ret != nullptr)
      setActor("OTHER", ret);
    return ret != nullptr;
    });
  bindExt("wld_detectitem", [this](ActorPtr ref, int flags) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    if(wrld == nullptr || npc == nullptr)
      return false;
    Item* ret  = nullptr;
    float dist = std::numeric_limits<float>::max();
    wrld->detectItem(npc->position(), float(npc->handle().senses_range), [&](Item& it) {
      if((it.handle().main_flag & flags) == 0)
        return;
      const float d = (npc->position() - it.position()).quadLength();
      if(d < dist) {
        ret  = &it;
        dist = d;
        }
      });
    if(ret != nullptr)
      setItemSlot(ret);
    return ret != nullptr;
    });
  bindExt("wld_spawnnpcrange", [this](ActorPtr ref, int clsId, int count, float) {
    auto* wrld = activeWorld();
    auto* at   = resolveNpc(ref);
    if(wrld == nullptr || at == nullptr || clsId <= 0)
      return;
    if(const auto* reg = rules.contentRegistry()) {
      if(const auto* arch = reg->findNpcByRuntimeId(uint32_t(clsId)); arch != nullptr && arch->disabled)
        return;
      }
    for(int32_t i = 0; i < count; ++i) {
      if(auto* npc = wrld->addNpc(size_t(clsId), at->position()))
        rules.fixNpcPosition(*npc, at->rotation() + 360.f * float(i) / float(std::max(1, count)), 100.f);
      }
    });
  bindExt("wld_sendtrigger", [this](std::string_view target) {
    auto* wrld = activeWorld();
    if(wrld == nullptr || target.empty())
      return;
    wrld->triggerEvent(TriggerEvent(std::string(target), "", wrld->tickCount(), TriggerEvent::T_Trigger));
    });
  bindExt("wld_senduntrigger", [this](std::string_view target) {
    auto* wrld = activeWorld();
    if(wrld == nullptr || target.empty())
      return;
    wrld->triggerEvent(TriggerEvent(std::string(target), "", wrld->tickCount(), TriggerEvent::T_Untrigger));
    });
  bindExt("wld_israining", [this]() {
    auto* wrld = activeWorld();
    return wrld != nullptr && wrld->isRaining();
    });

  // --- Model / visual externals ---
  bindExt("mdl_setvisual", [this](ActorPtr ref, std::string_view vis) {
    if(auto* npc = resolveNpc(ref))
      npc->setVisual(vis);
    });
  bindExt("mdl_setvisualbody", [this](ActorPtr ref, std::string_view body, int bodyTex, int bodyColor,
                                      std::string_view head, int headTex, int teethTex, int armor) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr)
      return;
    npc->setVisualBody(headTex, teethTex, bodyTex, bodyColor, body, head);
    if(armor > 0) {
      if(npc->itemCount(uint32_t(armor)) == 0)
        npc->addItem(uint32_t(armor), 1);
      npc->useItem(uint32_t(armor), Item::NSLOT, true);
      }
    });
  bindExt("mdl_setmodelfatness", [this](ActorPtr ref, float fat) {
    if(auto* npc = resolveNpc(ref))
      npc->setFatness(fat);
    });
  bindExt("mdl_applyoverlaymds", [this](ActorPtr ref, std::string_view ov) {
    if(auto* npc = resolveNpc(ref))
      npc->addOverlay(Resources::loadSkeleton(ov), 0);
    });
  bindExt("mdl_applyoverlaymdstimed", [this](ActorPtr ref, std::string_view ov, int ticks) {
    if(auto* npc = resolveNpc(ref); npc != nullptr && ticks > 0)
      npc->addOverlay(Resources::loadSkeleton(ov), uint64_t(ticks));
    });
  bindExt("mdl_removeoverlaymds", [this](ActorPtr ref, std::string_view ov) {
    if(auto* npc = resolveNpc(ref))
      npc->delOverlay(Resources::loadSkeleton(ov));
    });
  bindExt("mdl_setmodelscale", [this](ActorPtr ref, float x, float y, float z) {
    if(auto* npc = resolveNpc(ref))
      npc->setScale(x, y, z);
    });
  bindExt("mdl_startfaceani", [this](ActorPtr ref, std::string_view ani, float intensity, float sec) {
    if(auto* npc = resolveNpc(ref))
      npc->startFaceAnim(ani, intensity, uint64_t(std::max(0.f, sec) * 1000.f));
    });
  bindExt("mdl_applyrandomani",     [](ActorPtr, std::string_view, std::string_view) {});
  bindExt("mdl_applyrandomanifreq", [](ActorPtr, std::string_view, float) {});
  bindExt("mdl_applyrandomfaceani", [](ActorPtr, std::string_view, float, float, float, float, float) {});

  // --- NPC query & mutation externals ---
  bindExt("npc_settofightmode", [this](ActorPtr ref, int weaponSym) {
    if(auto* npc = resolveNpc(ref); npc != nullptr && weaponSym >= 0)
      npc->setToFightMode(size_t(weaponSym));
    });
  bindExt("npc_settofistmode", [this](ActorPtr ref) {
    if(auto* npc = resolveNpc(ref))
      npc->setToFistMode();
    });
  bindExt("npc_isinstate", [this](ActorPtr ref, int st) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->isInState(uint32_t(st));
    });
  bindExt("npc_isinroutine", [this](ActorPtr ref, int st) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->isInRoutine(uint32_t(st));
    });
  bindExt("npc_wasinstate", [this](ActorPtr ref, int st) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->wasInState(uint32_t(st));
    });
  bindExt("npc_getdisttowp", [this](ActorPtr ref, std::string_view wp) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    return (wrld != nullptr && npc != nullptr) ? NpcEngineCalls::distanceToWaypoint(*wrld, *npc, wp)
                                               : std::numeric_limits<int32_t>::max();
    });
  bindExt("npc_exchangeroutine", [this](ActorPtr ref, std::string_view rname) {
    if(auto* npc = resolveNpc(ref))
      rules.exchangeNpcRoutine(*npc, rname);
    });
  bindExt("npc_isdead", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc == nullptr || rules.isDead(*npc);
    });
  bindExt("npc_knowsinfo", [this](ActorPtr ref, int infoId) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && doesNpcKnowInfo(npc->handle(), size_t(infoId));
    });
  bindExt("npc_settalentskill", [this](ActorPtr ref, int t, int lvl) {
    if(auto* npc = resolveNpc(ref))
      npc->setTalentSkill(Talent(t), lvl);
    });
  bindExt("npc_gettalentskill", [this](ActorPtr ref, int t) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr ? npc->talentSkill(Talent(t)) : 0;
    });
  bindExt("npc_settalentvalue", [this](ActorPtr ref, int t, int lvl) {
    if(auto* npc = resolveNpc(ref))
      npc->setTalentValue(Talent(t), lvl);
    });
  bindExt("npc_gettalentvalue", [this](ActorPtr ref, int t) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr ? npc->talentValue(Talent(t)) : 0;
    });
  bindExt("npc_setrefusetalk", [this](ActorPtr ref, int sec) {
    if(auto* npc = resolveNpc(ref))
      npc->setRefuseTalkSeconds(sec);
    });
  bindExt("npc_refusetalk", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->isRefuseTalk();
    });
  bindExt("npc_hasitems", [this](ActorPtr ref, int itemId) {
    auto* npc = resolveNpc(ref);
    return (npc != nullptr && itemId > 0) ? int(npc->itemCount(uint32_t(itemId))) : 0;
    });
  bindExt("npc_hasspell", [this](ActorPtr ref, int splId) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->inventory().hasSpell(splId);
    });
  bindExt("npc_getinvitem", [this](ActorPtr ref, int itemId) {
    auto* npc = resolveNpc(ref);
    auto* itm = (npc != nullptr && itemId > 0) ? npc->getItem(uint32_t(itemId)) : nullptr;
    setItemSlot(itm);
    return itm != nullptr ? int(itm->clsId()) : -1;
    });
  bindExt("npc_getinvitembyslot", [this](ActorPtr ref, int cat, int slotnr) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr) {
      setItemSlot(nullptr);
      return 0;
      }
    ItmFlags f = ITM_CAT_NONE;
    switch(cat) {
      case 1: f = ItmFlags(ITM_CAT_NF | ITM_CAT_FF | ITM_CAT_MUN); break;
      case 2: f = ITM_CAT_ARMOR; break;
      case 3: f = ITM_CAT_RUNE; break;
      case 4: f = ITM_CAT_MAGIC; break;
      case 5: f = ITM_CAT_FOOD; break;
      case 6: f = ITM_CAT_POTION; break;
      case 7: f = ITM_CAT_DOCS; break;
      case 8: f = ItmFlags(ITM_CAT_LIGHT | ITM_CAT_NONE); break;
      default: setItemSlot(nullptr); return 0;
      }
    auto* itm = npc->inventory().findByFlags(f, uint32_t(slotnr));
    setItemSlot(itm);
    return itm != nullptr ? int(itm->count()) : 0;
    });
  bindExt("npc_removeinvitem", [this](ActorPtr ref, int itemId) {
    if(auto* npc = resolveNpc(ref); npc != nullptr && itemId > 0)
      npc->delItem(uint32_t(itemId), 1);
    return 0;
    });
  bindExt("npc_removeinvitems", [this](ActorPtr ref, int itemId, int amount) {
    if(auto* npc = resolveNpc(ref); npc != nullptr && itemId > 0 && amount > 0)
      npc->delItem(uint32_t(itemId), uint32_t(amount));
    return 0;
    });
  bindExt("npc_getbodystate", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr ? int(npc->bodyState()) : 0;
    });
  bindExt("npc_getlookattarget", [this](ActorPtr ref) -> ActorPtr {
    auto* npc = resolveNpc(ref);
    return (npc != nullptr && npc->lookAtTarget() != nullptr) ? npcHandle(npc->lookAtTarget()) : nullptr;
    });
  bindExt("npc_getdisttonpc", [this](ActorPtr aRef, ActorPtr bRef) {
    auto* a = resolveNpc(aRef);
    auto* b = resolveNpc(bRef);
    if(a == nullptr || b == nullptr)
      return std::numeric_limits<int32_t>::max();
    const float d = std::sqrt(a->qDistTo(*b));
    return d > float(std::numeric_limits<int32_t>::max()) ? std::numeric_limits<int32_t>::max() : int(d);
    });
  bindExt("npc_hasequippedarmor", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->currentArmor() != nullptr;
    });
  bindExt("npc_setperctime", [this](ActorPtr ref, float sec) {
    if(auto* npc = resolveNpc(ref))
      npc->setPerceptionTime(uint64_t(std::max(0.f, sec) * 1000.f));
    });
  bindExt("npc_percenable", [this](ActorPtr ref, int pr, int fn) {
    if(auto* npc = resolveNpc(ref); npc != nullptr && fn >= 0)
      npc->setPerceptionEnable(PercType(pr), size_t(fn));
    });
  bindExt("npc_percdisable", [this](ActorPtr ref, int pr) {
    if(auto* npc = resolveNpc(ref))
      npc->setPerceptionDisable(PercType(pr));
    });
  bindExt("npc_getnearestwp", [this](ActorPtr ref) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    return (wrld != nullptr && npc != nullptr) ? NpcEngineCalls::nearestWaypoint(*wrld, *npc) : std::string{};
    });
  bindExt("npc_getnextwp", [this](ActorPtr ref) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    auto* wp   = (wrld != nullptr && npc != nullptr) ? wrld->findNextWayPoint(*npc) : nullptr;
    return wp != nullptr ? wp->name : std::string{};
    });
  bindExt("npc_clearaiqueue", [this](ActorPtr ref) {
    if(auto* npc = resolveNpc(ref))
      npc->clearAiQueue();
    });
  bindExt("npc_isplayer", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->isPlayer();
    });
  bindExt("npc_getstatetime", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr ? int(npc->stateTime() / 1000) : 0;
    });
  bindExt("npc_setstatetime", [this](ActorPtr ref, int val) {
    if(auto* npc = resolveNpc(ref))
      npc->setStateTime(int64_t(val) * 1000);
    });
  bindExt("npc_changeattribute", [this](ActorPtr ref, int atr, int val) {
    if(auto* npc = resolveNpc(ref); npc != nullptr && atr >= 0)
      npc->changeAttribute(Attribute(atr), val, false);
    });
  bindExt("npc_isonfp", [this](ActorPtr ref, std::string_view val) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->isOnFreePoint(val);
    });
  bindExt("npc_getheighttonpc", [this](ActorPtr aRef, ActorPtr bRef) {
    auto* a = resolveNpc(aRef);
    auto* b = resolveNpc(bRef);
    return (a != nullptr && b != nullptr) ? NpcEngineCalls::heightDifference(*a, *b) : 0;
    });
  bindExt("npc_getequippedmeleeweapon", [this](ActorPtr ref) -> ItemPtr {
    auto* npc = resolveNpc(ref);
    return (npc != nullptr && npc->currentMeleeWeapon() != nullptr) ? itemHandle(npc->currentMeleeWeapon()) : nullptr;
    });
  bindExt("npc_getequippedrangedweapon", [this](ActorPtr ref) -> ItemPtr {
    auto* npc = resolveNpc(ref);
    return (npc != nullptr && npc->currentRangedWeapon() != nullptr) ? itemHandle(npc->currentRangedWeapon()) : nullptr;
    });
  bindExt("npc_getequippedarmor", [this](ActorPtr ref) -> ItemPtr {
    auto* npc = resolveNpc(ref);
    return (npc != nullptr && npc->currentArmor() != nullptr) ? itemHandle(npc->currentArmor()) : nullptr;
    });
  bindExt("npc_canseenpc", [this](ActorPtr aRef, ActorPtr bRef) {
    auto* a = resolveNpc(aRef);
    auto* b = resolveNpc(bRef);
    return a != nullptr && b != nullptr && a->canSeeNpc(*b, false);
    });
  bindExt("npc_canseenpcfreelos", [this](ActorPtr aRef, ActorPtr bRef) {
    auto* a = resolveNpc(aRef);
    auto* b = resolveNpc(bRef);
    return a != nullptr && b != nullptr && a->canSeeNpc(*b, true);
    });
  bindExt("npc_canseeitem", [this](ActorPtr aRef, ItemPtr iRef) {
    auto* a = resolveNpc(aRef);
    auto* i = resolveItem(iRef);
    return a != nullptr && i != nullptr && a->canSeeItem(*i, false);
    });
  bindExt("npc_hasequippedweapon", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && (npc->currentMeleeWeapon() != nullptr || npc->currentRangedWeapon() != nullptr);
    });
  bindExt("npc_hasequippedmeleeweapon", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->currentMeleeWeapon() != nullptr;
    });
  bindExt("npc_hasequippedrangedweapon", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->currentRangedWeapon() != nullptr;
    });
  bindExt("npc_getactivespell", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    Item* w   = npc != nullptr ? npc->activeWeapon() : nullptr;
    if(w == nullptr || !w->isSpellOrRune())
      return -1;
    setItemSlot(w);
    return int(w->spellId());
    });
  bindExt("npc_getactivespellisscroll", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    Item* w   = npc != nullptr ? npc->activeWeapon() : nullptr;
    return w != nullptr && w->isSpell();
    });
  bindExt("npc_getactivespellcat", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    Item* w   = npc != nullptr ? npc->activeWeapon() : nullptr;
    if(w == nullptr || !w->isSpellOrRune())
      return int(SPELL_GOOD);
    return int(rules.spellDesc(w->spellId()).spell_type);
    });
  bindExt("npc_setactivespellinfo", [this](ActorPtr ref, int v) {
    if(auto* npc = resolveNpc(ref))
      npc->setActiveSpellInfo(v);
    return 0;
    });
  bindExt("npc_getactivespelllevel", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr ? npc->activeSpellLevel() : 0;
    });
  bindExt("npc_isinfightmode", [this](ActorPtr ref, int modeI) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr)
      return false;
    const auto st   = npc->weaponState();
    const auto mode = FightMode(modeI);
    if(mode == FightMode::FMODE_NONE)  return st == WeaponState::NoWeapon;
    if(mode == FightMode::FMODE_FIST)  return st == WeaponState::Fist;
    if(mode == FightMode::FMODE_MELEE) return st == WeaponState::W1H || st == WeaponState::W2H;
    if(mode == FightMode::FMODE_FAR)   return st == WeaponState::Bow || st == WeaponState::CBow;
    if(mode == FightMode::FMODE_MAGIC) return st == WeaponState::Mage;
    return false;
    });
  bindExt("npc_settarget", [this](ActorPtr ref, ActorPtr othRef) {
    if(auto* npc = resolveNpc(ref))
      npc->setTarget(resolveNpc(othRef));
    });
  bindExt("npc_gettarget", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    if(npc != nullptr && npc->target() != nullptr) {
      setActor("OTHER", npc->target());
      return true;
      }
    setActor("OTHER", nullptr);
    return false;
    });
  bindExt("npc_getnexttarget", [this](ActorPtr ref) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    Npc*  ret  = nullptr;
    if(wrld != nullptr && npc != nullptr) {
      float dist = float(npc->handle().senses_range);
      dist *= dist;
      wrld->detectNpc(npc->position(), float(npc->handle().senses_range), [&](Npc& oth) {
        if(&oth != npc && !oth.isDown() && oth.isEnemy(*npc) &&
           npc->canSenseNpc(oth, true) != SensesBit::SENSE_NONE) {
          const float qd = oth.qDistTo(*npc);
          if(qd < dist) {
            dist = qd;
            ret  = &oth;
            }
          }
        });
      if(ret != nullptr)
        npc->setTarget(ret);
      }
    setActor("OTHER", ret);
    return ret != nullptr;
    });
  bindExt("npc_sendpassiveperc", [this](ActorPtr nRef, int id, ActorPtr vRef, ActorPtr oRef) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(nRef);
    auto* oth  = resolveNpc(oRef);
    auto* vic  = resolveNpc(vRef);
    if(wrld == nullptr || npc == nullptr || oth == nullptr)
      return;
    if(vic != nullptr)
      wrld->sendPassivePerc(*npc, *oth, *vic, id);
    else
      wrld->sendPassivePerc(*npc, *oth, id);
    });
  bindExt("npc_sendsingleperc", [this](ActorPtr nRef, ActorPtr oRef, int id) {
    auto* npc = resolveNpc(nRef);
    auto* oth = resolveNpc(oRef);
    if(npc != nullptr && oth != nullptr)
      oth->perceptionProcess(*npc, nullptr, 0, PercType(id));
    });
  bindExt("npc_checkinfo", [this](ActorPtr ref, int imp) {
    auto* npc = resolveNpc(ref);
    Npc* hero = nullptr;
    if(const auto* o = storyOwnedInstance("OTHER"))
      hero = resolveNpc(*o);
    if(npc == nullptr || hero == nullptr)
      return false;
    auto choices = collectStockDialogChoices(hero->handlePtr(), npc->handlePtr(), {}, imp != 0);
    return !choices.empty();
    });
  bindExt("npc_getportalguild", [this](ActorPtr ref) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    return (wrld != nullptr && npc != nullptr) ? int(wrld->guildOfRoom(npc->portalName())) : int(kGilNone);
    });
  bindExt("npc_isinplayersroom", [this](ActorPtr ref) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    auto* pl   = wrld != nullptr ? wrld->player() : nullptr;
    return npc != nullptr && pl != nullptr && pl->portalName() == npc->portalName();
    });
  bindExt("npc_getreadiedweapon", [this](ActorPtr ref) -> ItemPtr {
    auto* npc = resolveNpc(ref);
    Item* w   = npc != nullptr ? npc->activeWeapon() : nullptr;
    if(w != nullptr) {
      setItemSlot(w);
      return itemHandle(w);
      }
    return nullptr;
    });
  bindExt("npc_hasreadiedweapon", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr)
      return false;
    const auto ws = npc->weaponState();
    return ws == WeaponState::W1H || ws == WeaponState::W2H || ws == WeaponState::Bow || ws == WeaponState::CBow;
    });
  bindExt("npc_hasreadiedmeleeweapon", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr)
      return false;
    const auto ws = npc->weaponState();
    return ws == WeaponState::W1H || ws == WeaponState::W2H;
    });
  bindExt("npc_hasreadiedrangedweapon", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr)
      return false;
    const auto ws = npc->weaponState();
    return ws == WeaponState::Bow || ws == WeaponState::CBow;
    });
  bindExt("npc_hasrangedweaponwithammo", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->inventory().hasRangedWeaponWithAmmo();
    });
  bindExt("npc_isdrawingspell", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    Item* w   = npc != nullptr ? npc->activeWeapon() : nullptr;
    if(w == nullptr || !w->isSpell())
      return 0;
    setItemSlot(w);
    return int(w->clsId());
    });
  bindExt("npc_isdrawingweapon", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    Item* w   = npc != nullptr ? npc->activeWeapon() : nullptr;
    if(w == nullptr || !w->isSpell())
      return 0;
    setItemSlot(w);
    return int(w->clsId());
    });
  bindExt("npc_perceiveall", [](ActorPtr) {});
  bindExt("npc_stopani", [this](ActorPtr ref, std::string_view name) {
    if(auto* npc = resolveNpc(ref))
      npc->stopAnim(name);
    });
  bindExt("npc_settrueguild", [this](ActorPtr ref, int gil) {
    if(auto* npc = resolveNpc(ref))
      npc->setTrueGuild(gil);
    return 0;
    });
  bindExt("npc_gettrueguild", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr ? int(npc->trueGuild()) : int(kGilNone);
    });
  bindExt("npc_clearinventory", [this](ActorPtr ref) {
    if(auto* npc = resolveNpc(ref))
      npc->clearInventory();
    });
  bindExt("npc_getattitude", [this](ActorPtr aRef, ActorPtr bRef) {
    auto* a = resolveNpc(aRef);
    auto* b = resolveNpc(bRef);
    return (a != nullptr && b != nullptr) ? int(rules.personAttitude(*a, *b)) : int(ATT_NEUTRAL);
    });
  bindExt("npc_getpermattitude", [this](ActorPtr aRef, ActorPtr bRef) {
    auto* a = resolveNpc(aRef);
    auto* b = resolveNpc(bRef);
    return (a != nullptr && b != nullptr) ? int(rules.personAttitude(*a, *b)) : int(ATT_NEUTRAL);
    });
  bindExt("npc_setattitude", [this](ActorPtr ref, int att) {
    if(auto* npc = resolveNpc(ref))
      npc->setAttitude(Attitude(att));
    });
  bindExt("npc_settempattitude", [this](ActorPtr ref, int att) {
    if(auto* npc = resolveNpc(ref))
      npc->setTempAttitude(Attitude(att));
    });
  bindExt("npc_hasbodyflag", [this](ActorPtr ref, int flag) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->hasStateFlag(BodyState(flag));
    });
  bindExt("npc_getlasthitspellid", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr ? npc->lastHitSpellId() : 0;
    });
  bindExt("npc_getlasthitspellcat", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr)
      return int(SPELL_GOOD);
    return int(rules.spellDesc(npc->lastHitSpellId()).spell_type);
    });
  bindExt("npc_playani", [this](ActorPtr ref, std::string_view name) {
    if(auto* npc = resolveNpc(ref))
      npc->playAnimByName(name, BS_NONE);
    });
  bindExt("npc_isdetectedmobownedbynpc", [this](ActorPtr usrRef, ActorPtr npcRef) {
    auto* usr = resolveNpc(usrRef);
    auto* npc = resolveNpc(npcRef);
    if(usr == nullptr || npc == nullptr || usr->interactive() == nullptr)
      return false;
    const auto name = symbolName(uint32_t(npc->instanceSymbol()));
    return !name.empty() && name == usr->interactive()->ownerName();
    });
  bindExt("npc_isdetectedmobownedbyguild", [](ActorPtr, int) { return false; });
  bindExt("npc_getdetectedmob", [this](ActorPtr ref) {
    auto* usr = resolveNpc(ref);
    return (usr != nullptr && usr->detectedMob() != nullptr) ? std::string(usr->detectedMob()->schemeName()) : std::string{};
    });
  bindExt("npc_ownedbynpc", [this](ItemPtr itmRef, ActorPtr npcRef) {
    auto* itm = resolveItem(itmRef);
    auto* npc = resolveNpc(npcRef);
    if(itm == nullptr || npc == nullptr)
      return false;
    const auto* ownerSlot = ownedInstance(uint32_t(itm->handle().owner));
    return ownerSlot != nullptr && ownerSlot->get() == static_cast<NpcInstance*>(npc->handlePtr().get());
    });
  bindExt("npc_canseesource", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && npc->canSeeSource();
    });
  bindExt("npc_isincutscene", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    return npc != nullptr && GameHost::inst().isNpcInDialog(*npc);
    });
  bindExt("npc_getdisttoitem", [this](ActorPtr nRef, ItemPtr iRef) {
    auto* npc = resolveNpc(nRef);
    auto* itm = resolveItem(iRef);
    if(npc == nullptr || itm == nullptr)
      return std::numeric_limits<int32_t>::max();
    return int((itm->position() - npc->position()).length());
    });
  bindExt("npc_getheighttoitem", [this](ActorPtr nRef, ItemPtr iRef) {
    auto* npc = resolveNpc(nRef);
    auto* itm = resolveItem(iRef);
    if(npc == nullptr || itm == nullptr)
      return std::numeric_limits<int32_t>::max();
    return std::abs(int(itm->position().y - npc->position().y));
    });
  bindExt("npc_getdisttoplayer", [this](ActorPtr nRef) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(nRef);
    auto* pl   = wrld != nullptr ? wrld->player() : nullptr;
    if(npc == nullptr || pl == nullptr)
      return std::numeric_limits<int32_t>::max();
    const float l = (pl->position() - npc->position()).length();
    return l > float(std::numeric_limits<int32_t>::max()) ? std::numeric_limits<int32_t>::max() : int(l);
    });

  // --- AI queue externals ---
  bindExt("ai_processinfos", [this](ActorPtr ref) {
    auto* npc = resolveNpc(ref);
    auto* wrld = activeWorld();
    auto* pl = wrld != nullptr ? wrld->player() : nullptr;
    if(npc != nullptr && pl != nullptr) {
      resetAiOutOrderId();
      npc->aiPush(AiQueue::aiProcessInfo(*pl));
      }
    });
  bindExt("ai_output", [this](ActorPtr sRef, ActorPtr tRef, std::string_view outName) {
    auto* self   = resolveNpc(sRef);
    auto* target = resolveNpc(tRef);
    if(self != nullptr && target != nullptr)
      self->aiPush(AiQueue::aiOutput(*target, outName, nextAiOutOrderId()));
    });
  bindExt("ai_stopprocessinfos", [this](ActorPtr sRef) {
    if(auto* self = resolveNpc(sRef))
      self->aiPush(AiQueue::aiStopProcessInfo(nextAiOutOrderId()));
    });
  bindExt("ai_standup",          [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiStandup()); });
  bindExt("ai_standupquick",     [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiStandupQuick()); });
  bindExt("ai_continueroutine",  [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiContinueRoutine()); });
  bindExt("ai_stoplookat",       [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiStopLookAt()); });
  bindExt("ai_lookat", [this](ActorPtr ref, std::string_view wp) {
    auto* wrld = activeWorld();
    if(auto* n = resolveNpc(ref); n != nullptr && wrld != nullptr)
      n->aiPush(AiQueue::aiLookAt(wrld->findPoint(wp)));
    });
  bindExt("ai_lookatnpc",        [this](ActorPtr s, ActorPtr t) { if(auto* n = resolveNpc(s)) n->aiPush(AiQueue::aiLookAtNpc(resolveNpc(t))); });
  bindExt("ai_removeweapon",     [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiRemoveWeapon()); });
  bindExt("ai_unreadyspell",     [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiRemoveWeapon()); });
  bindExt("ai_turnaway",         [this](ActorPtr s, ActorPtr t) { if(auto* n = resolveNpc(s)) n->aiPush(AiQueue::aiTurnAway(resolveNpc(t))); });
  bindExt("ai_turntonpc",        [this](ActorPtr s, ActorPtr t) { if(auto* n = resolveNpc(s)) n->aiPush(AiQueue::aiTurnToNpc(resolveNpc(t))); });
  bindExt("ai_whirlaround",      [this](ActorPtr s, ActorPtr t) { if(auto* n = resolveNpc(s)) n->aiPush(AiQueue::aiWhirlToNpc(resolveNpc(t))); });
  bindExt("ai_outputsvm", [this](ActorPtr sRef, ActorPtr tRef, std::string_view name) {
    auto* s = resolveNpc(sRef);
    auto* t = resolveNpc(tRef);
    if(s != nullptr && t != nullptr)
      s->aiPush(AiQueue::aiOutputSvm(*t, name, nextAiOutOrderId()));
    });
  bindExt("ai_outputsvm_overlay", [this](ActorPtr sRef, ActorPtr tRef, std::string_view name) {
    auto* s = resolveNpc(sRef);
    auto* t = resolveNpc(tRef);
    if(s != nullptr && t != nullptr)
      s->aiPush(AiQueue::aiOutputSvmOverlay(*t, name, nextAiOutOrderId()));
    });
  bindExt("ai_startstate", [this](ActorPtr sRef, int func, int st, std::string_view wp) {
    auto* self = resolveNpc(sRef);
    if(self == nullptr || func <= 0)
      return;
    Npc* oth = nullptr;
    Npc* vic = nullptr;
    if(const auto* o = storyOwnedInstance("OTHER"))
      oth = resolveNpc(*o);
    if(const auto* v = storyOwnedInstance("VICTIM"))
      vic = resolveNpc(*v);
    const auto& stateDef = rules.aiState(size_t(func));
    const ScriptFn init  = stateDef.funcIni != 0 ? ScriptFn(stateDef.funcIni) : ScriptFn(size_t(func));
    self->aiPush(AiQueue::aiStartState(init, st, oth, vic, wp));
    });
  bindExt("ai_playani", [this](ActorPtr ref, std::string_view name) {
    if(auto* n = resolveNpc(ref))
      n->aiPush(AiQueue::aiPlayAnim(name));
    });
  bindExt("ai_stopfx", [this](ActorPtr ref, std::string_view name) {
    auto* gs = GameServices::tryInst();
    if(auto* n = resolveNpc(ref); n != nullptr && gs != nullptr)
      if(const auto* vfx = gs->loadVisualFx(name))
        n->stopEffect(*vfx);
    });
  bindExt("ai_setwalkmode", [this](ActorPtr ref, int modeBits) {
    if(auto* n = resolveNpc(ref))
      NpcEngineCalls::setWalkMode(*n, modeBits);
    });
  bindExt("ai_wait",   [this](ActorPtr ref, float sec) { if(auto* n = resolveNpc(ref); n != nullptr && sec > 0.f) n->aiPush(AiQueue::aiWait(uint64_t(sec * 1000.f))); });
  bindExt("ai_waitms", [this](ActorPtr ref, int ms)    { if(auto* n = resolveNpc(ref); n != nullptr && ms > 0) n->aiPush(AiQueue::aiWait(uint64_t(ms))); });
  bindExt("ai_aligntowp", [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiAlignToWp()); });
  bindExt("ai_gotowp", [this](ActorPtr ref, std::string_view wp) {
    auto* wrld = activeWorld();
    if(auto* n = resolveNpc(ref); n != nullptr && wrld != nullptr)
      NpcEngineCalls::gotoWaypoint(*wrld, *n, wp);
    });
  bindExt("ai_gotofp", [this](ActorPtr ref, std::string_view wp) {
    auto* wrld = activeWorld();
    if(auto* n = resolveNpc(ref); n != nullptr && wrld != nullptr)
      if(auto* to = wrld->findFreePoint(*n, wp))
        n->aiPush(AiQueue::aiGoToPoint(*to));
    });
  bindExt("ai_playanibs",             [this](ActorPtr ref, std::string_view ani, int bs) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiPlayAnimBs(ani, BodyState(bs))); });
  bindExt("ai_equiparmor",            [this](ActorPtr ref, int id) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiEquipArmor(id)); });
  bindExt("ai_equipbestarmor",        [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiEquipBestArmor()); });
  bindExt("ai_equipbestmeleeweapon",  [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiEquipBestMeleeWeapon()); return 0; });
  bindExt("ai_equipbestrangedweapon", [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiEquipBestRangedWeapon()); return 0; });
  bindExt("ai_usemob", [this](ActorPtr ref, std::string_view tg, int st) {
    if(auto* n = resolveNpc(ref))
      n->aiPush(AiQueue::aiUseMob(tg, st));
    return false;
    });
  bindExt("ai_teleport", [this](ActorPtr ref, std::string_view tg) {
    auto* wrld = activeWorld();
    if(auto* n = resolveNpc(ref); n != nullptr && wrld != nullptr)
      if(auto* pt = wrld->findPoint(tg))
        n->aiPush(AiQueue::aiTeleport(*pt));
    });
  bindExt("ai_stoppointat",       [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiStopPointAt()); });
  bindExt("ai_drawweapon",        [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiDrawWeapon()); });
  bindExt("ai_readymeleeweapon",  [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiReadyMeleeWeapon()); });
  bindExt("ai_readyrangedweapon", [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiReadyRangedWeapon()); });
  bindExt("ai_readyspell",        [this](ActorPtr ref, int spl, int mana) { if(auto* n = resolveNpc(ref); n != nullptr && mana > 0) n->aiPush(AiQueue::aiReadySpell(spl, mana)); });
  bindExt("ai_attack",            [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiAttack()); });
  bindExt("ai_flee",              [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiFlee()); });
  bindExt("ai_dodge",             [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiDodge()); });
  bindExt("ai_unequipweapons",    [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiUnEquipWeapons()); });
  bindExt("ai_unequiparmor",      [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiUnEquipArmor()); });
  bindExt("ai_gotonpc",           [this](ActorPtr s, ActorPtr t) { if(auto* n = resolveNpc(s)) n->aiPush(AiQueue::aiGoToNpc(resolveNpc(t))); });
  bindExt("ai_gotonextfp",        [this](ActorPtr ref, std::string_view to) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiGoToNextFp(to)); });
  bindExt("ai_aligntofp",         [this](ActorPtr ref) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiAlignToFp()); });
  bindExt("ai_useitem",           [this](ActorPtr ref, int it) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiUseItem(it)); });
  bindExt("ai_useitemtostate",    [this](ActorPtr ref, int it, int st) { if(auto* n = resolveNpc(ref)) n->aiPush(AiQueue::aiUseItemToState(it, st)); });
  bindExt("ai_setnpcstostate",    [this](ActorPtr ref, int st, int radius) { if(auto* n = resolveNpc(ref); n != nullptr && st > 0) n->aiPush(AiQueue::aiSetNpcsToState(size_t(st), radius)); });
  bindExt("ai_finishingmove",     [this](ActorPtr s, ActorPtr o) {
    auto* n = resolveNpc(s);
    auto* t = resolveNpc(o);
    if(n != nullptr && t != nullptr)
      n->aiPush(AiQueue::aiFinishingMove(*t));
    });
  bindExt("ai_takeitem", [this](ActorPtr s, ItemPtr it) {
    auto* n = resolveNpc(s);
    auto* i = resolveItem(it);
    if(n != nullptr && i != nullptr)
      n->aiPush(AiQueue::aiTakeItem(*i));
    });
  bindExt("ai_gotoitem", [this](ActorPtr s, ItemPtr it) {
    auto* n = resolveNpc(s);
    auto* i = resolveItem(it);
    if(n != nullptr && i != nullptr)
      n->aiPush(AiQueue::aiGotoItem(*i));
    });
  bindExt("ai_pointat", [this](ActorPtr s, std::string_view wp) {
    auto* wrld = activeWorld();
    auto* n    = resolveNpc(s);
    auto* to   = wrld != nullptr ? wrld->findPoint(wp) : nullptr;
    if(n != nullptr && to != nullptr)
      n->aiPush(AiQueue::aiPointAt(*to));
    });
  bindExt("ai_pointatnpc", [this](ActorPtr s, ActorPtr o) {
    auto* n = resolveNpc(s);
    auto* t = resolveNpc(o);
    if(n != nullptr && t != nullptr)
      n->aiPush(AiQueue::aiPointAtNpc(*t));
    });
  bindExt("ai_printscreen", [this](std::string_view msg, int x, int y, std::string_view font, int sec) {
    Npc* self = nullptr;
    if(const auto* s = storyOwnedInstance("SELF"))
      self = resolveNpc(*s);
    if(self == nullptr && activeWorld() != nullptr)
      self = activeWorld()->player();
    if(self != nullptr)
      self->aiPush(AiQueue::aiPrintScreen(sec, font, x, y, msg));
    else
      GameHost::inst().emitPrintScreen(msg, x, y, sec, Resources::font(font, Resources::FontType::Normal, 1.0));
    return 0;
    });

  // --- Inventory, routine, journal, perception, dialog & sound externals ---
  bindExt("mob_hasitems", [this](std::string_view tag, int item) {
    auto* wrld = activeWorld();
    return wrld != nullptr ? int(wrld->hasItems(tag, uint32_t(item))) : 0;
    });
  bindExt("ta_min", [this](ActorPtr ref, int h0, int m0, int h1, int m1, int action, std::string_view wp) {
    if(auto* npc = resolveNpc(ref))
      npc->addRoutine(gtime(h0, m0), gtime(h1, m1), uint32_t(action), wp);
    });
  bindExt("equipitem", [this](ActorPtr ref, int cls) {
    if(auto* npc = resolveNpc(ref); npc != nullptr && cls > 0)
      NpcEngineCalls::equipItem(*npc, uint32_t(cls));
    });
  bindExt("createinvitem", [this](ActorPtr ref, int itemInst) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr)
      return;
    if(itemInst <= 0 || (rules.contentRegistry() != nullptr && rules.contentRegistry()->isItemDisabled(uint32_t(itemInst)))) {
      setItemSlot(nullptr);
      return;
      }
    setItemSlot(npc->addItem(uint32_t(itemInst), 1));
    });
  bindExt("createinvitems", [this](ActorPtr ref, int itemInst, int amount) {
    auto* npc = resolveNpc(ref);
    if(npc == nullptr || amount <= 0)
      return;
    if(itemInst <= 0 || (rules.contentRegistry() != nullptr && rules.contentRegistry()->isItemDisabled(uint32_t(itemInst)))) {
      setItemSlot(nullptr);
      return;
      }
    setItemSlot(npc->addItem(uint32_t(itemInst), size_t(amount)));
    });
  bindExt("perc_setrange", [this](int perc, int dist) {
    if(perc >= 0 && perc < PERC_Count)
      rules.percRangesMut().range[perc] = dist;
    });
  bindExt("log_createtopic", [this](std::string_view topic, int section) {
    if(section != QuestLog::Mission && section != QuestLog::Note)
      return;
    rules.story().questLog().add(topic, QuestLog::Section(section));
    if(auto* wrld = activeWorld(); wrld != nullptr && wrld->modHost() != nullptr && wrld->modHost()->hasQuestChangedListener()) {
      RealWorldAdapter adapter(*wrld);
      adapter.setSymbolBridge(rules.symbolBridge());
      QuestRuntimeState qs;
      qs.id      = std::string(topic);
      qs.title   = std::string(topic);
      qs.section = (section == QuestLog::Note) ? QuestSection::Note : QuestSection::Mission;
      qs.status  = QuestStatus::Running;
      wrld->modHost()->dispatchQuestChanged(adapter, qs, {});
      }
    });
  bindExt("log_settopicstatus", [this](std::string_view topic, int status) {
    if(status != int(QuestLog::Status::Running) && status != int(QuestLog::Status::Success) &&
       status != int(QuestLog::Status::Failed) && status != int(QuestLog::Status::Obsolete))
      return;
    rules.story().questLog().setStatus(topic, QuestLog::Status(status));
    if(auto* wrld = activeWorld(); wrld != nullptr && wrld->modHost() != nullptr && wrld->modHost()->hasQuestChangedListener()) {
      RealWorldAdapter adapter(*wrld);
      adapter.setSymbolBridge(rules.symbolBridge());
      QuestRuntimeState qs;
      qs.id     = std::string(topic);
      qs.title  = std::string(topic);
      qs.status = QuestStatus(status);
      if(const auto* q = rules.story().questLog().findQuest(topic))
        qs.section = (q->section == QuestLog::Note) ? QuestSection::Note : QuestSection::Mission;
      wrld->modHost()->dispatchQuestChanged(adapter, qs, {});
      }
    });
  bindExt("log_addentry", [this](std::string_view topic, std::string_view entry) {
    rules.story().questLog().addEntry(topic, entry);
    if(auto* wrld = activeWorld(); wrld != nullptr && wrld->modHost() != nullptr && wrld->modHost()->hasQuestChangedListener()) {
      RealWorldAdapter adapter(*wrld);
      adapter.setSymbolBridge(rules.symbolBridge());
      QuestRuntimeState qs;
      qs.id    = std::string(topic);
      qs.title = std::string(topic);
      if(const auto* q = rules.story().questLog().findQuest(topic)) {
        qs.section = (q->section == QuestLog::Note) ? QuestSection::Note : QuestSection::Mission;
        qs.status  = QuestStatus(uint8_t(q->status));
        } else {
        qs.status = QuestStatus::Running;
        }
      wrld->modHost()->dispatchQuestChanged(adapter, qs, entry);
      }
    });
  bindExt("info_addchoice", [this](int infoInst, std::string_view text, int func) {
    if(auto* info = findInfo(uint32_t(infoInst))) {
      DialogChoiceRecord ch;
      ch.text     = std::string(text);
      ch.function = func;
      info->add_choice(ch);
      }
    });
  bindExt("info_clearchoices", [this](int infoInst) {
    if(auto* info = findInfo(uint32_t(infoInst)))
      info->choices.clear();
    });
  bindExt("infomanager_hasfinished", []() { return !GameHost::inst().isInDialog(); });
  bindExt("snd_play", [](std::string_view file) {
    GameHost::inst().emitGlobalSound(upperAscii(file));
    });
  bindExt("snd_play3d", [this](ActorPtr ref, std::string_view file) {
    auto* wrld = activeWorld();
    auto* npc  = resolveNpc(ref);
    if(wrld == nullptr || npc == nullptr)
      return;
    auto sfx = ::Sound(*wrld, ::Sound::T_3D, upperAscii(file), npc->centerPosition(), 0.f, false);
    sfx.play();
    });

  // --- Key native internal story helpers (B_*) backed by RPG-layer runtimes ---
  bindInt("b_initnpcglobals", [this]() {
    initNpcGlobals();
    });
  bindInt("b_initmonsterattitudes", [this]() {
    if(auto* reg = rules.contentRegistry(); reg != nullptr && reg->hasGuildRules())
      rules.guildTableMut().rebuild(&reg->guildRules(), &reg->modAttitudeOverrides());
    });
  bindInt("b_assignambientinfos", [this](ActorPtr actor) {
    assignAmbientInfos(actor);
    });
  bindInt("b_startotherroutine", [this](ActorPtr actor, std::string_view rname) {
    if(auto* npc = resolveNpc(actor))
      rules.exchangeNpcRoutine(*npc, rname);
    });
  bindInt("b_giveplayerxp", [this](int xp) {
    auto* wrld = activeWorld();
    auto* hero = wrld != nullptr ? wrld->player() : nullptr;
    if(hero == nullptr || xp <= 0)
      return;
    const RulesDef& rdef = rules.contentRegistry() != nullptr ? rules.contentRegistry()->rules() : RulesDef{};
    RpgProgression::applyLevelUpG2(rdef, *hero, xp, rules.levelUpCallback());
    });
  bindInt("b_killnpc", [this](int npcInst) {
    if(auto* npc = findNpcById(uint32_t(npcInst))) {
      if(npc->isDead())
        return;
      npc->handle().flags = NpcFlag(0); // clear immortal/ghost before lethal HP drop
      if(const size_t oldCoin = rules.findSymbolIndex("ITMI_OLDCOIN"); oldCoin != size_t(-1))
        npc->addItem(oldCoin, 1);
      npc->changeAttribute(ATR_HITPOINTS, -npc->attribute(ATR_HITPOINTSMAX), false);
      if(const ScriptFn deadFn = rules.findFunction("ZS_DEAD"); deadFn.isValid())
        npc->startState(deadFn, {});
      }
    });
  bindInt("b_removenpc", [this](int npcInst) {
    auto* wrld = activeWorld();
    if(wrld == nullptr || npcInst <= 0)
      return;
    if(auto* npc = findNpcById(uint32_t(npcInst)); npc != nullptr && !npc->isDead()) {
      npc->handle().flags = NpcFlag::NONE;
      const auto* totWp = wrld->findPoint("TOT");
      if(totWp != nullptr)
        npc->aiPush(AiQueue::aiTeleport(*totWp));
      rules.exchangeNpcRoutine(*npc, "TOT");
      npc->changeAttribute(ATR_HITPOINTS, -npc->attribute(ATR_HITPOINTSMAX), false);
      if(totWp != nullptr)
        npc->aiPush(AiQueue::aiTeleport(*totWp));
      }
    });
  bindInt("b_givedeathinv", [this](ActorPtr actor) {
    auto* npc  = resolveNpc(actor);
    auto* wrld = activeWorld();
    if(npc == nullptr || wrld == nullptr || rules.contentRegistry() == nullptr)
      return;
    if(auto* slot = storyOwnedInstance("B_GIVEDEATHINV.SLF"))
      *slot = actor;
    const int32_t yes = intConstant("TRUE").value_or(1);
    RpgTrophyRuntime::MatchContext tctx;
    tctx.selfActor = npc;
    if(const auto* selfSlot = storyOwnedInstance("SELF")) {
      if(auto* selfNpc = resolveNpc(*selfSlot))
        tctx.selfActor = selfNpc;
      }
    tctx.intConstant = [this](std::string_view s) -> std::optional<int32_t> {
      if(const auto c = intConstant(s))
        return c;
      if(const auto v = globalInt(s))
        return v;
      if(auto* br = rules.symbolBridge())
        return br->getInt(s);
      return std::nullopt;
      };
    tctx.symbolNpcId = [this](std::string_view s) -> std::optional<uint32_t> {
      const size_t idx = rules.findSymbolIndex(s);
      return idx != size_t(-1) ? std::optional<uint32_t>(uint32_t(idx)) : std::nullopt;
      };
    tctx.hasTalentIndex = [this, yes](size_t idx) -> bool {
      if(const auto* slot = state.find("PLAYER_TALENT_TAKEANIMALTROPHY")) {
        if(const auto* arr = std::get_if<ScriptVars::Array<int32_t>>(slot))
          return idx < arr->values.size() && arr->values[idx] == yes;
        }
      return false;
      };
    std::unordered_map<size_t, int32_t> cachedRolls;
    tctx.randomDrawRoll = [this, npc, &cachedRolls](size_t drawIdx) -> std::optional<int32_t> {
      if(auto it = cachedRolls.find(drawIdx); it != cachedRolls.end())
        return it->second;
      const int32_t roll = int32_t(rules.rand(100, npc));
      cachedRolls.emplace(drawIdx, roll);
      return roll;
      };
    const auto randFn = [this](uint32_t max, const Npc* who) { return rules.rand(max, who); };
    RpgTrophyRuntime::applyDeathTrophies(*npc, *rules.contentRegistry(), randFn, tctx);
    });
  }

} // namespace modkit
