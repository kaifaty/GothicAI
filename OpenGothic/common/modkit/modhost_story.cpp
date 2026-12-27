#include "modhost.h"
#include "modkit/modhooks.h"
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
    std::string storyKey(RpgStoryRuntime::FlagPrefix);
    storyKey.append(name);
    if(r->host->state.get(RpgStoryRuntime::StoryNamespace, storyKey).has_value()) {
      lua_pushinteger(ls, RpgStoryRuntime::flag(r->host->state, name));
      return 1;
      }
    if(r->host->currentWorld != nullptr) {
      if(auto* sb = r->host->currentWorld->symbolBridge()) {
        if(const auto v = sb->getInt(name); v.has_value()) {
          lua_pushinteger(ls, *v);
          return 1;
          }
        }
      if(const auto c = r->host->currentWorld->storyConst(name); c.has_value()) {
        lua_pushinteger(ls, *c);
        return 1;
        }
      }
    lua_pushinteger(ls, 0);
    return 1;
    });

  addQueryFn("story_const", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    const auto name = checkedText(ls, 1);
    if(r->host->currentWorld != nullptr) {
      if(const auto c = r->host->currentWorld->storyConst(name); c.has_value()) {
        lua_pushinteger(ls, *c);
        return 1;
        }
      }
    lua_pushinteger(ls, 0);
    return 1;
    });

  addQueryFn("npc_alive", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    const auto sym = checkedText(ls, 1);
    bool alive = false;
    if(r->host->currentWorld != nullptr) {
      const EntityId id = r->host->currentWorld->npcBySymbol(sym);
      if(id.valid() && r->host->currentWorld->entityExists(id))
        alive = !r->host->currentWorld->isDead(id);
      }
    lua_pushboolean(ls, alive ? 1 : 0);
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

  addTxMethod("spawn_item_at", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:spawn_item_at called outside world.transaction");
    const auto itemId   = checkedText(ls, 2);
    const auto waypoint = checkedText(ls, 3);
    const uint32_t cnt  = (lua_gettop(ls) >= 4 && !lua_isnil(ls, 4))
                            ? uint32_t(std::max<int32_t>(1, readLuaInt(ls, 4)))
                            : 1u;
    r->host->currentTx->addSpawnItemAtPoint(std::string(itemId), std::string(waypoint), cnt);
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("play_video", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:play_video called outside world.transaction");
    const auto videoName = checkedText(ls, 2);
    const bool skippable = (lua_gettop(ls) >= 3 && !lua_isnil(ls, 3)) ? (lua_toboolean(ls, 3) != 0) : false;
    r->host->currentTx->addPlayVideo(std::string(videoName), skippable);
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("call_story_ir", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:call_story_ir called outside world.transaction");
    const auto fnOrJson = checkedText(ls, 2);
    EntityId selfEnt{};
    EntityId otherEnt{};
    std::string npcSymbol;
    std::vector<int32_t> intArgs;
    if(lua_gettop(ls) >= 3) {
      if(lua_type(ls, 3) == LUA_TSTRING) {
        npcSymbol = std::string(checkedText(ls, 3));
        } else if(lua_isnumber(ls, 3)) {
        selfEnt = EntityId{uint64_t(std::max(0.0, lua_tonumber(ls, 3)))};
        }
      }
    if(lua_gettop(ls) >= 4 && lua_isnumber(ls, 4))
      otherEnt = EntityId{uint64_t(std::max(0.0, lua_tonumber(ls, 4)))};
    if(lua_gettop(ls) >= 5 && lua_istable(ls, 5)) {
      const int n = lua_objlen(ls, 5);
      intArgs.reserve(size_t(n));
      for(int i = 1; i <= n; ++i) {
        lua_rawgeti(ls, 5, i);
        if(lua_isnumber(ls, -1))
          intArgs.push_back(readLuaInt(ls, -1));
        lua_pop(ls, 1);
        }
      }
    r->host->currentTx->addCallStoryIr(std::string(fnOrJson), selfEnt, otherEnt, std::move(intArgs), std::move(npcSymbol));
    lua_pushboolean(ls, 1);
    return 1;
    });

  addTxMethod("kill_npc", [](lua_State* ls) -> int {
    auto* r = runtimeFromUpvalue(ls);
    if(r->host->currentTx == nullptr)
      luaL_error(ls, "tx:kill_npc called outside world.transaction");
    const EntityId target{uint64_t(std::max(0.0, luaL_checknumber(ls, 2)))};
    r->host->currentTx->addKillNpc(target);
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
  collectHooksForKeys("trigger.fire", {in.triggerId, in.handler}, targets);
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
        lua_pushlstring(s, c->in->handler.data(), c->in->handler.size()); lua_rawsetfield(s, -2, "handler");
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

WorldEnterHookResult ModHost::evaluateWorldEnter(IWorldAdapter& world, const WorldEnterHookInput& in) {
  WorldEnterHookResult res;
  if(!hasWorldEnterHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("world.enter", {in.worldId, in.worldStem}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const WorldEnterHookInput* in = nullptr;
    WorldEnterHookResult       out{};
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.initBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->in->hero.raw));                             lua_rawsetfield(s, -2, "hero");
        lua_pushlstring(s, c->in->worldId.data(), c->in->worldId.size());       lua_rawsetfield(s, -2, "world");
        lua_pushlstring(s, c->in->worldId.data(), c->in->worldId.size());       lua_rawsetfield(s, -2, "world_id");
        lua_pushlstring(s, c->in->worldStem.data(), c->in->worldStem.size());   lua_rawsetfield(s, -2, "world_stem");
        lua_pushlstring(s, c->in->prevWorld.data(), c->in->prevWorld.size());   lua_rawsetfield(s, -2, "prev_world");
        lua_pushlstring(s, c->in->waypoint.data(), c->in->waypoint.size());     lua_rawsetfield(s, -2, "waypoint");
        lua_pushboolean(s, c->in->firstTime ? 1 : 0);                           lua_rawsetfield(s, -2, "first_enter");
        lua_pushboolean(s, c->in->firstTime ? 1 : 0);                           lua_rawsetfield(s, -2, "first_time");
        lua_pushinteger(s, c->in->chapter);                                     lua_rawsetfield(s, -2, "chapter");
        lua_pushinteger(s, c->in->heroGuild);                                   lua_rawsetfield(s, -2, "hero_guild");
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

void ModHost::evaluateWorldLeave(IWorldAdapter& world, const WorldLeaveHookInput& in) {
  if(!hasWorldLeaveHook())
    return;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("world.leave", {in.worldId, in.worldStem}, targets);
  if(targets.empty())
    return;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    invokeProtected(
      *entry.mod, entry.fnRef, 0, config.cpuBudgetUs,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<const WorldLeaveHookInput*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->hero.raw));                           lua_rawsetfield(s, -2, "hero");
        lua_pushlstring(s, c->worldId.data(), c->worldId.size());         lua_rawsetfield(s, -2, "world");
        lua_pushlstring(s, c->worldId.data(), c->worldId.size());         lua_rawsetfield(s, -2, "world_id");
        lua_pushlstring(s, c->worldStem.data(), c->worldStem.size());     lua_rawsetfield(s, -2, "world_stem");
        lua_pushlstring(s, c->nextWorld.data(), c->nextWorld.size());     lua_rawsetfield(s, -2, "next_world");
        lua_pushlstring(s, c->waypoint.data(), c->waypoint.size());       lua_rawsetfield(s, -2, "waypoint");
        return 1;
        },
      nullptr,
      const_cast<WorldLeaveHookInput*>(&in));
    }
  }

PerceptionAssessHookResult ModHost::evaluatePerceptionAssess(IWorldAdapter& world, const PerceptionAssessHookInput& in) {
  PerceptionAssessHookResult res;
  if(!hasPerceptionAssessHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("perception.assess", {in.perceptionName, in.npcSymbol}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const PerceptionAssessHookInput* in = nullptr;
    PerceptionAssessHookResult       out{};
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs * 2u,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->in->npc.raw));                                 lua_rawsetfield(s, -2, "npc");
        lua_pushlstring(s, c->in->npcSymbol.data(), c->in->npcSymbol.size());      lua_rawsetfield(s, -2, "npc_symbol");
        lua_pushnumber(s, double(c->in->other.raw));                               lua_rawsetfield(s, -2, "other");
        lua_pushlstring(s, c->in->otherSymbol.data(), c->in->otherSymbol.size());  lua_rawsetfield(s, -2, "other_symbol");
        lua_pushnumber(s, double(c->in->victim.raw));                              lua_rawsetfield(s, -2, "victim");
        lua_pushlstring(s, c->in->perceptionName.data(), c->in->perceptionName.size()); lua_rawsetfield(s, -2, "perception");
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
      if(res.handled || res.cancel)
        return res;
      }
    }
  return res;
  }

AiStateHookResult ModHost::evaluateAiStateEnter(IWorldAdapter& world, const AiStateHookInput& in) {
  AiStateHookResult res;
  if(!hasAiStateEnterHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("ai_state.enter", {in.stateName, in.npcSymbol}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const AiStateHookInput* in = nullptr;
    AiStateHookResult       out{};
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs * 2u,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->in->npc.raw));                            lua_rawsetfield(s, -2, "npc");
        lua_pushlstring(s, c->in->npcSymbol.data(), c->in->npcSymbol.size()); lua_rawsetfield(s, -2, "npc_symbol");
        lua_pushnumber(s, double(c->in->other.raw));                          lua_rawsetfield(s, -2, "other");
        lua_pushlstring(s, c->in->stateName.data(), c->in->stateName.size()); lua_rawsetfield(s, -2, "state");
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
      if(res.handled || res.cancel)
        return res;
      }
    }
  return res;
  }

void ModHost::evaluateAiStateExit(IWorldAdapter& world, const AiStateHookInput& in) {
  if(!hasAiStateExitHook())
    return;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("ai_state.exit", {in.stateName, in.npcSymbol}, targets);
  if(targets.empty())
    return;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    invokeProtected(
      *entry.mod, entry.fnRef, 0, config.syncHookBudgetUs * 2u,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<const AiStateHookInput*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->npc.raw));                          lua_rawsetfield(s, -2, "npc");
        lua_pushlstring(s, c->npcSymbol.data(), c->npcSymbol.size());   lua_rawsetfield(s, -2, "npc_symbol");
        lua_pushnumber(s, double(c->other.raw));                        lua_rawsetfield(s, -2, "other");
        lua_pushlstring(s, c->stateName.data(), c->stateName.size());   lua_rawsetfield(s, -2, "state");
        return 1;
        },
      nullptr,
      const_cast<AiStateHookInput*>(&in));
    }
  }

CrimeReportHookResult ModHost::evaluateCrimeReport(IWorldAdapter& world, const CrimeReportHookInput& in) {
  CrimeReportHookResult res;
  if(!hasCrimeReportHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("crime.report", {in.witnessSymbol}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const CrimeReportHookInput* in = nullptr;
    CrimeReportHookResult       out{};
    };

  for(const auto& entry : targets) {
    if(entry.mod == nullptr || !entry.mod->enabled || entry.mod->L == nullptr)
      continue;
    Ctx ctx{&in, {}};
    const bool ok = invokeProtected(
      *entry.mod, entry.fnRef, 1, config.syncHookBudgetUs * 2u,
      [](lua_State* s, void* ud) -> int {
        auto* c = static_cast<Ctx*>(ud);
        lua_newtable(s);
        lua_pushnumber(s, double(c->in->witness.raw));                                lua_rawsetfield(s, -2, "witness");
        lua_pushlstring(s, c->in->witnessSymbol.data(), c->in->witnessSymbol.size()); lua_rawsetfield(s, -2, "witness_symbol");
        lua_pushnumber(s, double(c->in->offender.raw));                               lua_rawsetfield(s, -2, "offender");
        lua_pushinteger(s, c->in->crime);                                             lua_rawsetfield(s, -2, "crime");
        lua_pushinteger(s, c->in->day);                                               lua_rawsetfield(s, -2, "day");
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
          if(rawFieldBool(s, baseIdx, "cancel", v))
            c->out.cancel = v;
          double ov = 0.0;
          if(rawFieldNumber(s, baseIdx, "crime", ov) && std::isfinite(ov))
            c->out.crimeOverride = int32_t(std::llround(ov));
          }
        },
      &ctx);
    if(ok) {
      res.cancel |= ctx.out.cancel;
      if(ctx.out.crimeOverride.has_value())
        res.crimeOverride = ctx.out.crimeOverride;
      if(res.cancel)
        return res;
      }
    }
  return res;
  }

CombatDodgeHookResult ModHost::evaluateCombatDodge(IWorldAdapter& world, const CombatDodgeHookInput& in) {
  CombatDodgeHookResult res;
  if(!hasCombatDodgeHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("combat.dodge", {in.kind, in.actorSymbol}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);
  ScopeValue<bool>           roScope(inReadOnlyHook, true);

  struct Ctx final {
    const CombatDodgeHookInput* in = nullptr;
    CombatDodgeHookResult       out{};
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
        lua_pushnumber(s, double(c->in->actor.raw));                              lua_rawsetfield(s, -2, "actor");
        lua_pushlstring(s, c->in->actorSymbol.data(), c->in->actorSymbol.size()); lua_rawsetfield(s, -2, "actor_symbol");
        lua_pushlstring(s, c->in->kind.data(), c->in->kind.size());               lua_rawsetfield(s, -2, "kind");
        lua_pushlstring(s, c->in->direction.data(), c->in->direction.size());     lua_rawsetfield(s, -2, "direction");
        lua_pushnumber(s, double(c->in->staminaCost));                            lua_rawsetfield(s, -2, "stamina_cost");
        lua_pushnumber(s, double(c->in->iFrameEndMs));                            lua_rawsetfield(s, -2, "iframe_end_ms");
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
          if(rawFieldBool(s, baseIdx, "cancel", v))
            c->out.cancel = v;
          double num = 0.0;
          if(rawFieldNumber(s, baseIdx, "stamina_cost", num) && std::isfinite(num) && num >= 0.0)
            c->out.staminaCostOverride = float(num);
          if(rawFieldNumber(s, baseIdx, "iframe_end_ms", num) && std::isfinite(num) && num >= 0.0)
            c->out.iFrameEndMsOverride = uint64_t(std::llround(num));
          }
        },
      &ctx);
    if(ok) {
      res.cancel |= ctx.out.cancel;
      if(ctx.out.staminaCostOverride.has_value())
        res.staminaCostOverride = ctx.out.staminaCostOverride;
      if(ctx.out.iFrameEndMsOverride.has_value())
        res.iFrameEndMsOverride = ctx.out.iFrameEndMsOverride;
      if(res.cancel)
        return res;
      }
    }
  return res;
  }

AiToolCallHookResult ModHost::evaluateAiToolCall(IWorldAdapter& world, const AiToolCallHookInput& in) {
  AiToolCallHookResult res;
  if(!hasAiToolCallHook())
    return res;

  std::vector<IndexedHookRef> targets;
  collectHooksForKeys("ai.tool_call", {in.toolName, in.npcSymbol}, targets);
  if(targets.empty())
    return res;

  ScopeValue<IWorldAdapter*> worldScope(currentWorld, &world);

  struct Ctx final {
    const AiToolCallHookInput* in = nullptr;
    AiToolCallHookResult       out{};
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
        lua_pushlstring(s, c->in->toolName.data(), c->in->toolName.size());   lua_rawsetfield(s, -2, "tool");
        lua_pushlstring(s, c->in->npcSymbol.data(), c->in->npcSymbol.size()); lua_rawsetfield(s, -2, "npc_symbol");
        lua_pushnumber(s, double(c->in->npc.raw));                            lua_rawsetfield(s, -2, "npc");
        lua_pushnumber(s, double(c->in->player.raw));                         lua_rawsetfield(s, -2, "player");
        lua_pushlstring(s, c->in->argsJson.data(), c->in->argsJson.size());   lua_rawsetfield(s, -2, "args_json");
        return 1;
        },
      [](lua_State* s, void* ud, int baseIdx) {
        auto* c = static_cast<Ctx*>(ud);
        if(lua_type(s, baseIdx) == LUA_TBOOLEAN) {
          c->out.handled = true;
          c->out.ok      = (lua_toboolean(s, baseIdx) != 0);
          return;
          }
        if(lua_type(s, baseIdx) == LUA_TSTRING) {
          size_t len = 0;
          const char* str = lua_tolstring(s, baseIdx, &len);
          c->out.handled = true;
          c->out.ok      = true;
          if(str != nullptr)
            c->out.message.assign(str, len);
          return;
          }
        if(lua_istable(s, baseIdx)) {
          c->out.handled = true;
          bool b = true;
          if(rawFieldBool(s, baseIdx, "handled", b))
            c->out.handled = b;
          if(rawFieldBool(s, baseIdx, "ok", b))
            c->out.ok = b;
          rawFieldString(s, baseIdx, "message", c->out.message);
          }
        },
      &ctx);
    if(ok && ctx.out.handled) {
      res = std::move(ctx.out);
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
    if(const auto* bridge = world.symbolBridge(); bridge && bridge->isProgramDialog(dlg->id))
      continue;
    if(!RpgStoryRuntime::checkDialogConditions(*dlg, state, npcSymbol, important, curChapter, stockKnown))
      continue;
    if(!dlg->conditionIrJson.empty() &&
       !RpgStoryRuntime::evaluateConditionIr(dlg->conditionIrJson, state, &world, playerId, npc, npcSymbol))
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
    auto decl = RpgStoryRuntime::collectSubChoices(*dlg, state, &world, player, npc, npcSymbol);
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

bool ModHost::presentChapter(IWorldAdapter& world, int32_t previous, int32_t next,
                             const std::function<void()>& banner) {
  // A program can introduce the same chapter inside its approved transition.
  auto show = [&] {
    if(!chapterPresented) {
      chapterPresented = true;
      banner();
      }
    return true;
    };
  if(enteringChapter == next)
    return show();
  return enterChapter(world, previous, next, show);
  }

bool ModHost::enterChapter(IWorldAdapter& world, int32_t previous, int32_t next,
                           const std::function<bool()>& apply, std::vector<ModEvent>* events) {
  if(next < 1 || enteringChapter == next || inChapterEnterHook)
    return false;
  ScopeValue<int32_t> guard(enteringChapter, next);
  ScopeValue<bool> presented(chapterPresented, false);
  ChapterEnterHookInput in;
  in.hero      = world.heroId();
  in.heroGuild = world.guild(in.hero);
  in.chapter   = next;
  if(activeRegistry != nullptr) {
    if(const auto* cd = activeRegistry->findChapterByNumber(next); cd != nullptr && !cd->disabled)
      in.chapterId = cd->id;
    }
  if(evaluateChapterEnter(world, in).cancel || !apply())
    return false;
  if(previous != next && world.currentChapter().value_or(RpgStoryRuntime::chapter(state)) == next) {
    ModEvent event{"modkit:chapter_changed", {{"chapter", int64_t(next)}}};
    if(events)
      events->push_back(std::move(event));
    else
      emitEvent(world, event);
    }
  return true;
  }

bool ModHost::advanceStoryChapter(IWorldAdapter& world, int32_t newChapter, std::vector<ModEvent>* events) {
  auto bannerSink = [this, &world](const ChapterBanner& b) {
    world.onChapterChanged(b.chapter, activeRegistry ? activeRegistry->findChapterByNumber(b.chapter) : nullptr);
    };
  auto onQuestChanged = [this, &world](const QuestRuntimeState& q, std::string_view entry) {
    dispatchQuestChanged(world, q, entry);
    };

  return enterChapter(world, RpgStoryRuntime::chapter(state), newChapter, [&] {
    return RpgStoryRuntime::advanceChapterInStore(
      activeRegistry, state, newChapter, world.guild(world.heroId()), world, bannerSink, onQuestChanged);
    }, events);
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
      if(!dlg->prependStepsIrJson.empty()) {
        const auto irRes = RpgStoryRuntime::executeStepsIr(
          dlg->prependStepsIrJson, activeRegistry, state, world, player, npc, dlg->ownerMod,
          onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
        out.openTrade |= irRes.openTrade;
        out.endDialog |= irRes.endDialog;
        }
      if(!dlg->stepsIrJson.empty()) {
        const auto irRes = RpgStoryRuntime::executeStepsIr(
          dlg->stepsIrJson, activeRegistry, state, world, player, npc, dlg->ownerMod,
          onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
        out.openTrade |= irRes.openTrade;
        out.endDialog |= irRes.endDialog;
        } else {
        if(!dlg->lines.empty())
          world.playDialogLines(player, npc, dlg->lines);
        if(!dlg->actions.empty()) {
          const auto ar = RpgStoryRuntime::executeActions(
            dlg->actions, activeRegistry, state, world, player, npc, dlg->ownerMod,
            onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
          out.openTrade |= ar.openTrade;
          out.endDialog |= ar.endDialog;
          }
        }
      if(!dlg->appendStepsIrJson.empty()) {
        const auto irRes = RpgStoryRuntime::executeStepsIr(
          dlg->appendStepsIrJson, activeRegistry, state, world, player, npc, dlg->ownerMod,
          onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
        out.openTrade |= irRes.openTrade;
        out.endDialog |= irRes.endDialog;
        }
      if(dlg->trade)
        out.openTrade = true;
      } else {
      for(const auto& ch : dlg->choices) {
        if(ch.id != choiceId)
          continue;
        if(!ch.stepsIrJson.empty()) {
          const auto irRes = RpgStoryRuntime::executeStepsIr(
            ch.stepsIrJson, activeRegistry, state, world, player, npc, dlg->ownerMod,
            onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
          out.openTrade |= irRes.openTrade;
          out.endDialog |= irRes.endDialog;
          } else {
          if(!ch.lines.empty())
            world.playDialogLines(player, npc, ch.lines);
          if(!ch.actions.empty()) {
            const auto ar = RpgStoryRuntime::executeActions(
              ch.actions, activeRegistry, state, world, player, npc, dlg->ownerMod,
              onChapterAdvance, onTriggerFire, onQuestChanged, onXpAdded);
            out.openTrade |= ar.openTrade;
            out.endDialog |= ar.endDialog;
            }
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
