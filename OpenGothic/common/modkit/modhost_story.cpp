#include "modhost.h"
#include "modhost_internal.h"
#include "rpg_story.h"

#include <lua.h>
#include <lualib.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>

namespace modkit {

using detail::checkedText;
using detail::rawFieldBool;
using detail::rawFieldNumber;
using detail::rawFieldString;
using detail::runtimeFromUpvalue;
using detail::ScopeValue;

namespace {

constexpr int kMaxHookSubChoices = 64;

int32_t readLuaInt(lua_State* L, int idx) {
  const double d = luaL_checknumber(L, idx);
  if(!std::isfinite(d))
    luaL_error(L, "expected finite number");
  return int32_t(std::llround(d));
  }

} // namespace

void ModHost::bindStoryQueryGlobals(ModRuntime& mod, lua_State* L) {
  // Expects `query` table on top of stack (from bindV2QueryGlobals).
  auto addQueryFn = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  addQueryFn("chapter", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    int32_t ch = RpgStoryRuntime::chapter(r->host->state);
    if(r->host->currentWorld != nullptr) {
      if(const auto liveCh = r->host->currentWorld->currentChapter(); liveCh.has_value())
        ch = *liveCh;
      }
    lua_pushinteger(ls, ch);
    return 1;
    });

  addQueryFn("flag", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    const auto name = checkedText(ls, 1);
    lua_pushinteger(ls, RpgStoryRuntime::flag(r->host->state, name));
    return 1;
    });

  addQueryFn("knows_dialog", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    const int argc = lua_gettop(ls);
    bool known = false;
    std::string_view dlgId;
    if(argc >= 2 && lua_type(ls, 2) == LUA_TSTRING) {
      const auto npcSym = checkedText(ls, 1);
      dlgId = checkedText(ls, 2);
      std::string_view owner;
      if(r->host->activeRegistry != nullptr) {
        if(const auto* d = r->host->activeRegistry->findDialog(dlgId))
          owner = d->ownerMod;
        }
      known = RpgStoryRuntime::knowsDialog(r->host->state, npcSym, dlgId, owner);
      } else {
      dlgId = checkedText(ls, 1);
      std::string_view owner;
      if(r->host->activeRegistry != nullptr) {
        if(const auto* d = r->host->activeRegistry->findDialog(dlgId))
          owner = d->ownerMod;
        }
      known = RpgStoryRuntime::knowsDialogAny(r->host->state, dlgId, owner);
      }
    if(!known && r->host->currentWorld != nullptr)
      known = r->host->currentWorld->knowsStockDialog(dlgId);
    lua_pushboolean(ls, known ? 1 : 0);
    return 1;
    });

  addQueryFn("string", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    const auto key = checkedText(ls, 1);
    std::string_view resolved;
    if(r->host->activeRegistry != nullptr) {
      resolved = r->host->activeRegistry->findStringText(key, "default");
      }
    if(resolved.empty() && r->host->currentWorld != nullptr)
      resolved = r->host->currentWorld->resolveString(key);
    lua_pushlstring(ls, resolved.data(), resolved.size());
    return 1;
    });
  }

void ModHost::bindStoryTxMethods(ModRuntime& mod, lua_State* L) {
  // Expects `tx` table on top of stack (from bindV2TxMethods).
  auto addTxMethod = [&](const char* name, lua_CFunction fn) {
    lua_pushlightuserdata(L, &mod);
    lua_pushcclosure(L, fn, name, 1);
    lua_setfield(L, -2, name);
    };

  addTxMethod("set_flag", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:set_flag called outside world.transaction");
    const auto name = checkedText(ls, 2);
    const int32_t val = lua_isboolean(ls, 3) ? (lua_toboolean(ls, 3) ? 1 : 0) : readLuaInt(ls, 3);
    r->host->currentTx->addSetStoryFlag(std::string(name), val);
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("add_flag", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:add_flag called outside world.transaction");
    const auto name = checkedText(ls, 2);
    const int32_t delta = readLuaInt(ls, 3);
    r->host->currentTx->addAddStoryFlag(std::string(name), delta);
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("set_chapter", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:set_chapter called outside world.transaction");
    const int32_t ch = readLuaInt(ls, 2);
    r->host->currentTx->addSetChapter(ch);
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("mark_dialog_known", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:mark_dialog_known called outside world.transaction");
    const auto npcSym = checkedText(ls, 2);
    const auto dlgId  = checkedText(ls, 3);
    r->host->currentTx->addMarkDialogKnown(std::string(npcSym), std::string(dlgId));
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("fire_trigger", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:fire_trigger called outside world.transaction");
    const auto trig = checkedText(ls, 2);
    r->host->currentTx->addFireTrigger(std::string(trig));
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("play_dialog_line", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:play_dialog_line called outside world.transaction");
    const EntityId player{uint64_t(std::max(0.0, luaL_checknumber(ls, 2)))};
    const EntityId npc{uint64_t(std::max(0.0, luaL_checknumber(ls, 3)))};
    DialogLineDef line;
    line.text = std::string(checkedText(ls, 4));
    if(lua_gettop(ls) >= 5 && !lua_isnil(ls, 5))
      line.hero = (lua_toboolean(ls, 5) != 0);
    if(lua_gettop(ls) >= 6 && lua_type(ls, 6) == LUA_TSTRING)
      line.audio = std::string(checkedText(ls, 6));
    if(lua_gettop(ls) >= 7 && lua_type(ls, 7) == LUA_TSTRING)
      line.anim = std::string(checkedText(ls, 7));
    r->host->currentTx->addPlayDialogLine(player, npc, std::move(line));
    lua_pushboolean(ls, 1);
    return 1;
    });
  }

DialogCanShowHookResult ModHost::evaluateDialogCanShow(IWorldAdapter& world, const DialogCanShowHookInput& in) {
  DialogCanShowHookResult res;
  if(!hasDialogCanShowHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("dialog.can_show", {in.dialogId, in.npcSymbol}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct Ctx final {
    const DialogCanShowHookInput* in = nullptr;
    bool decided = false;
    bool visible = true;
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, false, true};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushlstring(s, c->in->dialogId.data(), c->in->dialogId.size());   lua_rawsetfield(s, -2, "dialog_id");
        lua_pushnumber(s, double(c->in->npc.raw));                            lua_rawsetfield(s, -2, "npc");
        lua_pushlstring(s, c->in->npcSymbol.data(), c->in->npcSymbol.size()); lua_rawsetfield(s, -2, "npc_symbol");
        lua_pushnumber(s, double(c->in->player.raw));                         lua_rawsetfield(s, -2, "player");
        lua_pushboolean(s, c->in->important ? 1 : 0);                         lua_rawsetfield(s, -2, "important");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<Ctx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TBOOLEAN) {
          c->decided = true;
          c->visible = (lua_toboolean(s, baseIdx) != 0);
          }
        },
      &ctx);
    if(ok && ctx.decided) {
      res.decided = true;
      if(!ctx.visible) {
        res.visible = false;
        return res;
        }
      res.visible = true;
      }
    }
  return res;
  }

std::vector<ModDialogChoice> ModHost::evaluateDialogChoices(IWorldAdapter& world, const DialogChoicesHookInput& in) {
  std::vector<ModDialogChoice> out;
  if(!hasDialogChoicesHook())
    return out;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("dialog.choices", {in.dialogId, in.npcSymbol}, targets);
  if(targets.empty())
    return out;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct Ctx final {
    const DialogChoicesHookInput* in = nullptr;
    std::vector<ModDialogChoice>  choices;
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushlstring(s, c->in->dialogId.data(), c->in->dialogId.size());   lua_rawsetfield(s, -2, "dialog_id");
        lua_pushnumber(s, double(c->in->npc.raw));                            lua_rawsetfield(s, -2, "npc");
        lua_pushlstring(s, c->in->npcSymbol.data(), c->in->npcSymbol.size()); lua_rawsetfield(s, -2, "npc_symbol");
        lua_pushnumber(s, double(c->in->player.raw));                         lua_rawsetfield(s, -2, "player");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<Ctx*>(ud);
        if(!lua_istable(s, baseIdx))
          return;
        const int n = std::min(lua_objlen(s, baseIdx), kMaxHookSubChoices);
        for(int i = 1; i <= n; ++i) {
          lua_rawgeti(s, baseIdx, i);
          if(lua_istable(s, -1)) {
            const int idx = lua_gettop(s);
            ModDialogChoice ch;
            ch.dialogId = c->in->dialogId;
            rawFieldString(s, idx, "id", ch.choiceId);
            rawFieldString(s, idx, "title", ch.title);
            double nrVal = 10.0;
            if(rawFieldNumber(s, idx, "nr", nrVal) && std::isfinite(nrVal))
              ch.nr = int32_t(std::llround(nrVal));
            bool tr = false;
            if(rawFieldBool(s, idx, "is_trade", tr) || rawFieldBool(s, idx, "trade", tr))
              ch.isTrade = tr;
            if(!ch.choiceId.empty() && !ch.title.empty())
              c->choices.push_back(std::move(ch));
            }
          lua_pop(s, 1);
          }
        },
      &ctx);
    if(ok) {
      for(auto& ch : ctx.choices)
        out.push_back(std::move(ch));
      }
    }
  return out;
  }

DialogExecHookResult ModHost::evaluateDialogExec(IWorldAdapter& world, const DialogExecHookInput& in) {
  DialogExecHookResult res;
  if(!hasDialogExecHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("dialog.exec", {in.dialogId, in.npcSymbol}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const DialogExecHookInput* in = nullptr;
    DialogExecHookResult       out{};
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushlstring(s, c->in->dialogId.data(), c->in->dialogId.size());   lua_rawsetfield(s, -2, "dialog_id");
        lua_pushlstring(s, c->in->choiceId.data(), c->in->choiceId.size());   lua_rawsetfield(s, -2, "choice_id");
        lua_pushnumber(s, double(c->in->npc.raw));                            lua_rawsetfield(s, -2, "npc");
        lua_pushlstring(s, c->in->npcSymbol.data(), c->in->npcSymbol.size()); lua_rawsetfield(s, -2, "npc_symbol");
        lua_pushnumber(s, double(c->in->player.raw));                         lua_rawsetfield(s, -2, "player");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<Ctx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TBOOLEAN) {
          c->out.handled = (lua_toboolean(s, baseIdx) != 0);
          return;
          }
        if(lua_istable(s, baseIdx)) {
          bool v = false;
          if(rawFieldBool(s, baseIdx, "handled", v))
            c->out.handled = v;
          if(rawFieldBool(s, baseIdx, "open_trade", v))
            c->out.openTrade = v;
          if(rawFieldBool(s, baseIdx, "end_dialog", v))
            c->out.endDialog = v;
          }
        },
      &ctx);
    if(ok) {
      res.handled   |= ctx.out.handled;
      res.openTrade |= ctx.out.openTrade;
      res.endDialog |= ctx.out.endDialog;
      }
    }
  return res;
  }

ChapterEnterHookResult ModHost::evaluateChapterEnter(IWorldAdapter& world, const ChapterEnterHookInput& in) {
  ChapterEnterHookResult res;
  if(!hasChapterEnterHook() || inChapterEnterHook)
    return res;

  const std::string chapterNumKey = std::to_string(in.chapter);
  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("chapter.enter", {in.chapterId, chapterNumKey}, targets);
  if(targets.empty())
    return res;

  ScopeValue<bool>           reentrancyGuard(inChapterEnterHook, true);
  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const ChapterEnterHookInput* in = nullptr;
    ChapterEnterHookResult       out{};
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->in->hero.raw));                           lua_rawsetfield(s, -2, "hero");
        lua_pushinteger(s, c->in->chapter);                                   lua_rawsetfield(s, -2, "chapter");
        lua_pushlstring(s, c->in->chapterId.data(), c->in->chapterId.size()); lua_rawsetfield(s, -2, "chapter_id");
        lua_pushinteger(s, c->in->heroGuild);                                 lua_rawsetfield(s, -2, "hero_guild");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<Ctx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TBOOLEAN && lua_toboolean(s, baseIdx) == 0) {
          c->out.cancel = true;
          return;
          }
        if(lua_istable(s, baseIdx)) {
          bool v = false;
          if(rawFieldBool(s, baseIdx, "handled", v))
            c->out.handled = v;
          if(rawFieldBool(s, baseIdx, "cancel", v))
            c->out.cancel = v;
          }
        },
      &ctx);
    if(ok) {
      res.handled |= ctx.out.handled;
      res.cancel  |= ctx.out.cancel;
      if(res.cancel)
        return res;
      }
    }
  return res;
  }

TriggerFireHookResult ModHost::evaluateTriggerFire(IWorldAdapter& world, const TriggerFireHookInput& in) {
  TriggerFireHookResult res;
  if(!hasTriggerFireHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("trigger.fire", {in.triggerId, in.vobFunction}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const TriggerFireHookInput* in = nullptr;
    TriggerFireHookResult       out{};
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.cpuBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->in->hero.raw));                               lua_rawsetfield(s, -2, "hero");
        lua_pushlstring(s, c->in->triggerId.data(), c->in->triggerId.size());     lua_rawsetfield(s, -2, "trigger_id");
        lua_pushlstring(s, c->in->vobFunction.data(), c->in->vobFunction.size()); lua_rawsetfield(s, -2, "vob_function");
        lua_pushlstring(s, c->in->world.data(), c->in->world.size());             lua_rawsetfield(s, -2, "world");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<Ctx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TBOOLEAN && lua_toboolean(s, baseIdx) == 0) {
          c->out.cancel = true;
          return;
          }
        if(lua_istable(s, baseIdx)) {
          bool v = false;
          if(rawFieldBool(s, baseIdx, "handled", v))
            c->out.handled = v;
          if(rawFieldBool(s, baseIdx, "cancel", v))
            c->out.cancel = v;
          }
        },
      &ctx);
    if(ok) {
      res.handled |= ctx.out.handled;
      res.cancel  |= ctx.out.cancel;
      if(res.cancel)
        return res;
      }
    }
  return res;
  }

void ModHost::dispatchQuestChanged(IWorldAdapter& world, const QuestRuntimeState& quest, std::string_view newEntry) {
  if(!hasQuestChangedListener())
    return;
  emitEvent(world, RpgStoryRuntime::makeQuestChangedEvent(quest, newEntry, "quest.changed"), 0);
  }

void ModHost::collectDialogChoices(IWorldAdapter& world, EntityId npc, std::string_view npcSymbol,
                                   bool important, std::vector<ModDialogChoice>& out) {
  if(activeRegistry == nullptr || npcSymbol.empty())
    return;
  auto dialogs = activeRegistry->dialogsForNpc(npcSymbol);
  if(const size_t colon = npcSymbol.find(':'); colon != std::string_view::npos && colon + 1 < npcSymbol.size()) {
    auto byLocal = activeRegistry->dialogsForNpc(npcSymbol.substr(colon + 1));
    dialogs.insert(dialogs.end(), byLocal.begin(), byLocal.end());
    }
  if(const auto* arch = activeRegistry->findNpc(npcSymbol)) {
    if(!arch->id.empty() && arch->id != npcSymbol) {
      auto byId = activeRegistry->dialogsForNpc(arch->id);
      dialogs.insert(dialogs.end(), byId.begin(), byId.end());
      }
    if(!arch->aiPersona.empty() && arch->aiPersona != npcSymbol) {
      auto byPersona = activeRegistry->dialogsForNpc(arch->aiPersona);
      dialogs.insert(dialogs.end(), byPersona.begin(), byPersona.end());
      }
    }
  if(dialogs.empty())
    return;

  const EntityId playerId = world.heroId();
  const int32_t curChapter = world.currentChapter().value_or(RpgStoryRuntime::chapter(state));
  const auto stockKnown = [&world](std::string_view reqDlg) { return world.knowsStockDialog(reqDlg); };
  std::unordered_set<std::string_view> seen;
  for(const auto* dlg : dialogs) {
    if(dlg == nullptr || !seen.insert(dlg->id).second)
      continue;
    if(dlg->ownerMod == "base_gothic" || ContentRegistry::namespaceOf(dlg->id) == "base_gothic")
      continue;
    if(!RpgStoryRuntime::checkDialogConditions(*dlg, state, npcSymbol, important, curChapter, stockKnown))
      continue;

    if(hasDialogCanShowHook()) {
      DialogCanShowHookInput in;
      in.player    = playerId;
      in.npc       = npc;
      in.dialogId  = dlg->id;
      in.npcSymbol = std::string(npcSymbol);
      in.important = important;
      const auto hr = evaluateDialogCanShow(world, in);
      if(hr.decided && !hr.visible)
        continue;
      }

    ModDialogChoice ch;
    ch.dialogId  = dlg->id;
    ch.title     = dlg->title;
    ch.nr        = dlg->nr;
    ch.important = dlg->important;
    ch.isTrade   = dlg->trade;
    out.push_back(std::move(ch));
    }
  }

void ModHost::collectDialogSubChoices(IWorldAdapter& world, std::string_view dialogId,
                                      EntityId player, EntityId npc, std::string_view npcSymbol,
                                      std::vector<ModDialogChoice>& out) {
  if(activeRegistry == nullptr || dialogId.empty())
    return;
  const auto [baseId, choiceId] = RpgStoryRuntime::splitDialogAndChoice(dialogId);
  if(!choiceId.empty())
    return; // Sub-choices are leaves unless a hook supplies further branches.

  if(const auto* dlg = activeRegistry->findDialog(baseId); dlg != nullptr && !dlg->disabled) {
    auto decl = RpgStoryRuntime::collectSubChoices(*dlg, state);
    for(auto& c : decl)
      out.push_back(std::move(c));
    }

  if(hasDialogChoicesHook()) {
    DialogChoicesHookInput in;
    in.player    = player;
    in.npc       = npc;
    in.dialogId  = std::string(baseId);
    in.npcSymbol = std::string(npcSymbol);
    auto dyn = evaluateDialogChoices(world, in);
    for(auto& c : dyn)
      out.push_back(std::move(c));
    }

  std::stable_sort(out.begin(), out.end(), [](const ModDialogChoice& a, const ModDialogChoice& b) {
    return a.nr < b.nr;
    });
  }

bool ModHost::advanceStoryChapter(IWorldAdapter& world, int32_t newChapter) {
  if(newChapter < 1)
    return false;
  const EntityId heroId = world.heroId();
  const int32_t heroGuild = world.guild(heroId);

  RpgStoryRuntime::ChapterEnterGuard beforeEnter;
  if(hasChapterEnterHook() && !inChapterEnterHook) {
    beforeEnter = [this, &world, heroId](int32_t nextCh, int32_t guildId, const ChapterDef* cd) {
      ChapterEnterHookInput cin;
      cin.hero      = heroId;
      cin.chapter   = nextCh;
      cin.heroGuild = guildId;
      if(cd != nullptr)
        cin.chapterId = cd->id;
      const auto chr = evaluateChapterEnter(world, cin);
      return !chr.cancel;
      };
    }

  auto bannerSink = [this, &world](const ChapterBanner& b) {
    world.onChapterChanged(b.chapter, activeRegistry ? activeRegistry->findChapterByNumber(b.chapter) : nullptr);
    };
  auto onQuestChanged = [this, &world](const QuestRuntimeState& q, std::string_view entry) {
    dispatchQuestChanged(world, q, entry);
    };

  return RpgStoryRuntime::advanceChapterInStore(
    activeRegistry, state, newChapter, heroGuild, world, bannerSink, onQuestChanged, beforeEnter);
  }

bool ModHost::execDialog(IWorldAdapter& world, std::string_view dialogId,
                         EntityId player, EntityId npc, std::string_view npcSymbol) {
  return execDialogResult(world, dialogId, player, npc, npcSymbol).handled;
  }

DialogExecHookResult ModHost::execDialogResult(IWorldAdapter& world, std::string_view dialogId,
                                               EntityId player, EntityId npc, std::string_view npcSymbol) {
  const auto [baseId, choiceId] = RpgStoryRuntime::splitDialogAndChoice(dialogId);
  return execDialogChoice(world, baseId, choiceId, player, npc, npcSymbol);
  }

DialogExecHookResult ModHost::execDialogChoice(IWorldAdapter& world, std::string_view dialogId,
                                               std::string_view choiceId, EntityId player, EntityId npc,
                                               std::string_view npcSymbol) {
  DialogExecHookResult out;
  if(activeRegistry == nullptr || dialogId.empty())
    return out;
  const auto* dlg = activeRegistry->findDialog(dialogId);
  if(dlg == nullptr)
    return out;

  out.handled = true;

  bool hookHandled = false;
  if(hasDialogExecHook()) {
    DialogExecHookInput in;
    in.player    = player;
    in.npc       = npc;
    in.dialogId  = dlg->id;
    in.choiceId  = std::string(choiceId);
    in.npcSymbol = std::string(npcSymbol);
    const auto hr = evaluateDialogExec(world, in);
    out.openTrade |= hr.openTrade;
    out.endDialog |= hr.endDialog;
    hookHandled    = hr.handled;
    }

  if(!hookHandled) {
    auto onChapterAdvance = [&](int32_t nextCh) {
      advanceStoryChapter(world, nextCh);
      };
    auto onTriggerFire = [&](std::string_view trigFn) {
      world.fireTrigger(trigFn);
      };
    auto onQuestChanged = [&](const QuestRuntimeState& q, std::string_view entry) {
      dispatchQuestChanged(world, q, entry);
      };
    auto onXpAdded = [&](EntityId ent, int32_t) {
      checkLevelUp(world, ent);
      };

    if(choiceId.empty()) {
      if(!dlg->permanent)
        RpgStoryRuntime::markDialogKnown(state, npcSymbol, dlg->id, dlg->ownerMod);
      if(!dlg->lines.empty())
        world.playDialogLines(player, npc, dlg->lines);
      if(!dlg->actions.empty()) {
        const auto ar = RpgStoryRuntime::executeActions(
          dlg->actions, activeRegistry, state, world, player, npc, dlg->ownerMod,
          onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
        out.openTrade |= ar.openTrade;
        out.endDialog |= ar.endDialog;
        }
      if(dlg->trade)
        out.openTrade = true;
      } else {
      for(const auto& ch : dlg->choices) {
        if(ch.id != choiceId)
          continue;
        if(!ch.lines.empty())
          world.playDialogLines(player, npc, ch.lines);
        if(!ch.actions.empty()) {
          const auto ar = RpgStoryRuntime::executeActions(
            ch.actions, activeRegistry, state, world, player, npc, dlg->ownerMod,
            onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
          out.openTrade |= ar.openTrade;
          out.endDialog |= ar.endDialog;
          }
        if(ch.endDialog)
          out.endDialog = true;
        break;
        }
      }
    }

  ModEvent ev;
  ev.name = "modkit:dialog_chosen";
  ev.payload.emplace("dialog_id",  dlg->id);
  if(!choiceId.empty())
    ev.payload.emplace("choice_id", std::string(choiceId));
  ev.payload.emplace("npc",        int64_t(npc.raw));
  ev.payload.emplace("npc_symbol", std::string(npcSymbol));
  ev.payload.emplace("player",     int64_t(player.raw));
  emitEvent(world, ev, 0);
  return out;
  }

} // namespace modkit
