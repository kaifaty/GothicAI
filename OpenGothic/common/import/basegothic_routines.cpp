#include "import/basegothic_routines.h"

#include "activitydefinitions.h"
#include "daedalus/script.h"
#include "engineconstants.h"
#include "routinedefinitions.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

namespace BaseGothicRoutines {
namespace {

using Json = rapidjson::Value;

void addStr(Json& obj, const char* key, std::string_view val, rapidjson::Document::AllocatorType& a) {
  Json k(key, rapidjson::SizeType(std::strlen(key)), a);
  Json v(val.data(), rapidjson::SizeType(val.size()), a);
  obj.AddMember(std::move(k), std::move(v), a);
  }

void addStrRaw(Json& arr, std::string_view val, rapidjson::Document::AllocatorType& a) {
  Json v(val.data(), rapidjson::SizeType(val.size()), a);
  arr.PushBack(std::move(v), a);
  }

void writeJsonCompact(const fs::path& path, const rapidjson::Document& doc) {
  fs::create_directories(path.parent_path());
  rapidjson::StringBuffer buf;
  rapidjson::Writer<rapidjson::StringBuffer> w(buf);
  doc.Accept(w);
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  if(!f)
    throw std::runtime_error("cannot write " + path.string());
  f.write(buf.GetString(), std::streamsize(buf.GetSize()));
  f.put('\n');
  }

std::string sanitizeLocalId(std::string_view raw, std::string_view fallback) {
  std::string out;
  out.reserve(raw.size());
  for(char c : raw) {
    const unsigned char u = static_cast<unsigned char>(c);
    if(std::isalnum(u))
      out.push_back(char(std::tolower(u)));
    else if(c == '_' || c == '-' || c == '.')
      out.push_back(c);
    else if(!out.empty() && out.back() != '_')
      out.push_back('_');
    }
  while(!out.empty() && (out.front() == '_' || out.front() == '-' || out.front() == '.'))
    out.erase(out.begin());
  while(!out.empty() && (out.back() == '_' || out.back() == '-' || out.back() == '.'))
    out.pop_back();
  if(out.empty())
    out = std::string(fallback);
  return out;
  }

std::string makeUniqueCanonicalId(std::string_view raw, std::unordered_set<std::string>& seen, std::string_view fallback) {
  const std::string base = "base_gothic:" + sanitizeLocalId(raw, fallback);
  if(seen.insert(base).second)
    return base;
  for(size_t n = 2;; ++n) {
    std::string candidate = base + "_" + std::to_string(n);
    if(seen.insert(candidate).second)
      return candidate;
    }
  }

std::string itemCanonicalOrEmpty(const ExportContext& ctx, int32_t itemIdx) {
  if(itemIdx <= 0 || ctx.itemByIdx == nullptr)
    return {};
  const auto it = ctx.itemByIdx->find(uint32_t(itemIdx));
  if(it == ctx.itemByIdx->end())
    return {};
  return "base_gothic:" + sanitizeLocalId(it->second, "item");
  }

std::string readScriptString(daedalus::DaedalusScript* script, std::string_view symName) {
  if(script == nullptr)
    return {};
  const auto* sym = script->find_symbol_by_name(symName);
  if(sym == nullptr || sym->type() != daedalus::DaedalusDataType::STRING)
    return {};
  return std::string(sym->get_string());
  }

void splitSchemesIntoMap(std::string_view csv, int32_t bodyState, std::vector<std::pair<std::string, int32_t>>& out) {
  size_t pos = 0;
  while(pos <= csv.size()) {
    size_t comma = csv.find(',', pos);
    if(comma == std::string_view::npos)
      comma = csv.size();
    std::string_view tok = csv.substr(pos, comma - pos);
    while(!tok.empty() && std::isspace(static_cast<unsigned char>(tok.front())))
      tok.remove_prefix(1);
    while(!tok.empty() && std::isspace(static_cast<unsigned char>(tok.back())))
      tok.remove_suffix(1);
    if(!tok.empty()) {
      std::string upper;
      upper.reserve(tok.size());
      for(char c : tok)
        upper.push_back(char(std::toupper(static_cast<unsigned char>(c))));
      out.emplace_back(std::move(upper), bodyState);
      }
    if(comma == csv.size())
      break;
    pos = comma + 1;
    }
  }

struct StockStateMeta final {
  const char* state;
  const char* kind;
  int32_t     minStateTime;
  const char* wakeKind;
  int32_t     windowStartAivar;
  int32_t     windowEndAivar;
  const char* scheme;
  const char* requiredItem;
  int32_t     timerSeconds;
  };

// Declarative catalog of stock Gothic II ZS_* states outside ActivityDefinitions (MobActivity / PointActivity).
constexpr StockStateMeta kStockRoutineStates[] = {
  // Monster scheduler + time-window states (matching GameScript::monsterRoutineWindows & loadNativeRoutines)
  {"ZS_MM_ALLSCHEDULER",        "monster_scheduler", 0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_RTN_SLEEP",           "sleep",             0,  "none",      30, 31, "",           "",                     0},
  {"ZS_MM_RTN_REST",            "roam",              0,  "none",      32, 33, "FP_ROAM",    "",                     0},
  {"ZS_MM_RTN_ROAM",            "roam",              0,  "none",      34, 35, "FP_ROAM",    "",                     0},
  {"ZS_MM_RTN_EATGROUND",       "roam",              0,  "none",      36, 37, "FP_ROAM",    "",                     0},
  {"ZS_MM_RTN_WUSEL",           "roam",              0,  "none",      38, 39, "FP_ROAM",    "",                     0},
  {"ZS_MM_RTN_ORCSIT",          "roam",              0,  "none",      40, 41, "FP_ROAM",    "",                     0},
  {"ZS_GOLEMDOWN",              "roam",              0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_PAL_ZOMBIE",             "roam",              0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_RTN_DRAGONREST",      "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_RTN_FOLLOW_SHEEP",    "movement",          0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_RTN_FOLLOW_SHEEP_BALTHASAR", "movement",   0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_RTN_SUMMONED",        "movement",          0,  "none",      -1, -1, "",           "",                     0},
  // Human movement / sleep states
  {"ZS_GOTOBED",                "sleep",             0,  "none",      -1, -1, "BEDHIGH",    "",                     0},
  {"ZS_GOTOBED_DEEP",           "sleep",             0,  "none",      -1, -1, "BEDHIGH",    "",                     0},
  {"ZS_SLEEP",                  "sleep",             0,  "sleep",     -1, -1, "BEDHIGH",    "",                     0},
  {"ZS_SLEEP_DEEP",             "sleep",             0,  "sleep",     -1, -1, "BEDHIGH",    "",                     0},
  {"ZS_FLEETOWP",               "movement",          6,  "timer",     -1, -1, "",           "",                     0},
  {"ZS_RUNTOWP",                "movement",          6,  "timer",     -1, -1, "",           "",                     0},
  {"ZS_FOLLOW_PLAYER",          "movement",          0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_GUIDE_PLAYER",           "movement",          0,  "none",      -1, -1, "",           "",                     0},
  // Non-template point states
  {"ZS_GUARD_PASSAGE",          "point",             3,  "timer",     -1, -1, "",           "",                     0},
  {"ZS_PICK_FP",                "point",             0,  "none",      -1, -1, "FP_PICK",    "",                     0},
  {"ZS_PRACTICE_MAGIC",         "point",             0,  "none",      -1, -1, "FP_MAGIC",   "",                     0},
  {"ZS_PRACTICE_SWORD",         "point",             0,  "none",      -1, -1, "FP_FIGHT",   "",                     0},
  {"ZS_PRAY_INNOS_FP",          "point",             0,  "none",      -1, -1, "FP_PRAY",    "",                     0},
  {"ZS_PRAY_SLEEPER",           "point",             0,  "none",      -1, -1, "IDOL",       "",                     0},
  {"ZS_PRAY_SLEEPER_FP",        "point",             0,  "none",      -1, -1, "FP_PRAY",    "",                     0},
  {"ZS_STUDY_WP",               "point",             0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_BANDIT",                 "point",             0,  "none",      -1, -1, "FP_CAMPFIRE","",                     0},
  // Item-hold routines (10 states matching native G2 routine table)
  {"ZS_PLAY_LUTE",              "item",              0,  "none",      -1, -1, "FP_STAND",   "base_gothic:itmi_lute",         0},
  {"ZS_RAKE_FP",                "item",              0,  "none",      -1, -1, "FP_PICK",    "base_gothic:itmi_rake",         0},
  {"ZS_SMOKE_JOINT",            "item",              0,  "none",      -1, -1, "FP_STAND",   "base_gothic:itmi_joint",        5},
  {"ZS_SPIT_FIRE",              "item",              0,  "none",      -1, -1, "FP_STAND",   "base_gothic:itlstorchfirespit", 10},
  {"ZS_STAND_DRINKING",         "item",              0,  "none",      -1, -1, "FP_STAND",   "base_gothic:itfo_booze",        7},
  {"ZS_STAND_EATING",           "item",              0,  "none",      -1, -1, "FP_STAND",   "",                              5},
  {"ZS_STAND_SWEEPING",         "item",              0,  "none",      -1, -1, "FP_SWEEP",   "base_gothic:itmi_broom",        0},
  {"ZS_SWEEP_FP",               "item",              0,  "none",      -1, -1, "FP_SWEEP",   "base_gothic:itmi_brush",        0},
  {"ZS_WASH_FP",                "item",              0,  "none",      -1, -1, "FP_WASH",    "",                              0},
  {"ZS_GUARD_HAMMER",           "item",              0,  "none",      -1, -1, "FP_STAND",   "",                              5},
  // Social routines
  {"ZS_ANNOUNCE_HEROLD",        "social",            70, "herald",    -1, -1, "",           "",                     70},
  {"ZS_CIRCLE",                 "social",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_CONCERT",                "social",            0,  "concert",   -1, -1, "",           "",                     0},
  {"ZS_DANCE",                  "social",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_GHOST",                  "social",            5,  "timer",     -1, -1, "",           "",                     5},
  {"ZS_GHOSTWUSEL",             "social",            3,  "timer",     -1, -1, "",           "",                     3},
  {"ZS_PREACH_VATRAS",          "social",            13, "timer",     -1, -1, "",           "",                     13},
  {"ZS_SMALLTALK",              "social",            8,  "smalltalk", -1, -1, "FP_SMALLTALK","",                    8},
  {"ZS_STAND_DEMENTOR",         "social",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_STAND_RANGERMEETING",    "social",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_TALK",                   "social",            0,  "none",      -1, -1, "",           "",                     0},
  // Core combat / status / lifecycle states
  {"ZS_ATTACK",                 "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_FLEE",                   "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_WATCHFIGHT",             "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_OBSERVEPLAYER",          "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_CLEARROOM",              "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_REACTTODAMAGE",          "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_REACTTOWEAPON",          "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_COMMENTFAKEGUILD",       "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_GETMEAT",                "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_RANSACKBODY",            "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_ATTACK",              "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_THREATENENEMY",       "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_FLEE",                "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_HUNT",                "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_MM_EATBODY",             "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_DEAD",                   "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_UNCONSCIOUS",            "combat",            0,  "none",      -1, -1, "",           "",                     0},
  {"ZS_HEALSELF",               "combat",            0,  "none",      -1, -1, "",           "",                     0},
  };

} // namespace

void exportRoutines(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return;
  const fs::path& out = *ctx.outDir;

  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  const fs::path rtnPath = out / "definitions" / ctx.sha / "routines.json";
  if(ctx.script && fs::is_regular_file(rtnPath)) {
    const auto lib = RoutineDefinitions::read(out, ctx.sha);
    std::unordered_set<std::string> seenIds;
    for(const auto& [name, rows] : lib.routines) {
      const std::string cid = makeUniqueCanonicalId(name, seenIds, "routine");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "npc_id", cid, a);
      Json rArr(rapidjson::kArrayType);
      for(const auto& row : rows) {
        Json rObj(rapidjson::kObjectType);
        rObj.AddMember("start_hour", row.startHour, a);
        rObj.AddMember("start_minute", row.startMinute, a);
        rObj.AddMember("end_hour", row.endHour, a);
        rObj.AddMember("end_minute", row.endMinute, a);
        addStr(rObj, "state_id", row.state, a);
        addStr(rObj, "waypoint", row.waypoint, a);
        rArr.PushBack(std::move(rObj), a);
        }
      obj.AddMember("rows", std::move(rArr), a);
      arr.PushBack(std::move(obj), a);
      }
    }

  doc.AddMember("routines", std::move(arr), a);
  writeJsonCompact(out / "data" / "routines.json", doc);
  }

void exportActivities(const ExportContext& ctx) {
  if(ctx.outDir == nullptr)
    return;
  const fs::path& out = *ctx.outDir;

  rapidjson::Document doc(rapidjson::kObjectType);
  auto& a = doc.GetAllocator();
  Json arr(rapidjson::kArrayType);

  std::unordered_set<std::string> seenIds;

  const fs::path actPath = out / "definitions" / ctx.sha / "activities.json";
  if(ctx.script && fs::is_regular_file(actPath)) {
    const auto lib = ActivityDefinitions::read(out, ctx.sha);
    for(const auto& [name, mob] : lib.activities) {
      const std::string cid = makeUniqueCanonicalId(name, seenIds, "activity");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "kind", "mob", a);
      addStr(obj, "scheme", mob.scheme, a);
      addStr(obj, "approach", mob.approach == ActivityDefinitions::Approach::Distance ? "distance" : "nearest_waypoint", a);
      obj.AddMember("approach_distance", mob.approachDistance, a);
      obj.AddMember("walk_mode", mob.walkMode, a);
      obj.AddMember("busy_body_state", mob.busyBodyState, a);
      obj.AddMember("use_state", mob.useState, a);
      obj.AddMember("leave_state", mob.leaveState, a);
      obj.AddMember("loop_result", mob.loopResult, a);
      if(mob.skipApproachWhenBusy)
        obj.AddMember("skip_approach_when_busy", true, a);
      if(mob.item) {
        const std::string req = itemCanonicalOrEmpty(ctx, mob.item->required);
        if(!req.empty())
          addStr(obj, "required_item", req, a);
        if(mob.item->equip)
          obj.AddMember("equip_item", true, a);
        if(mob.item->endAction == ActivityDefinitions::MobActivity::Item::End::Use)
          addStr(obj, "item_end_action", "use", a);
        else if(mob.item->endAction == ActivityDefinitions::MobActivity::Item::End::Remove)
          addStr(obj, "item_end_action", "remove", a);
        const std::string endItm = itemCanonicalOrEmpty(ctx, mob.item->endItem);
        if(!endItm.empty())
          addStr(obj, "end_item", endItm, a);
        }
      if(mob.timer) {
        obj.AddMember("timer_seconds", mob.timer->timerSeconds, a);
        obj.AddMember("roll_range", mob.timer->rollRange, a);
        if(!mob.timer->rollVariable.empty())
          addStr(obj, "roll_variable", mob.timer->rollVariable, a);
        if(!mob.timer->gestures.empty()) {
          Json gArr(rapidjson::kArrayType);
          Json tArr(rapidjson::kArrayType);
          for(const auto& g : mob.timer->gestures) {
            addStrRaw(gArr, g.animation, a);
            tArr.PushBack(g.throughRoll, a);
            }
          obj.AddMember("gestures", std::move(gArr), a);
          obj.AddMember("gesture_thresholds", std::move(tArr), a);
          }
        }
      if(!mob.perceptions.empty())
        addStr(obj, "perceptions_hook", mob.perceptions, a);
      arr.PushBack(std::move(obj), a);
      }

    for(const auto& [name, pt] : lib.points) {
      const std::string cid = makeUniqueCanonicalId(name, seenIds, "activity");
      Json obj(rapidjson::kObjectType);
      addStr(obj, "id", cid, a);
      addStr(obj, "kind", "point", a);
      addStr(obj, "scheme", pt.point, a);
      addStr(obj, "approach", "distance", a);
      obj.AddMember("approach_distance", pt.approachDistance, a);
      obj.AddMember("walk_mode", pt.walkMode, a);
      obj.AddMember("busy_body_state", pt.enterBodyState, a);
      obj.AddMember("leave_body_state", pt.leaveBodyState, a);
      obj.AddMember("timer_seconds", pt.timerSeconds, a);
      obj.AddMember("roll_range", pt.rollRange, a);
      obj.AddMember("loop_result", pt.loopResult, a);
      const size_t formIdx = size_t(pt.form);
      if(formIdx < ActivityDefinitions::PointActivity::FormNames.size())
        addStr(obj, "point_form", ActivityDefinitions::PointActivity::FormNames[formIdx], a);
      if(!pt.enterAnimation.empty())
        addStr(obj, "enter_animation", pt.enterAnimation, a);
      if(!pt.leaveAnimation.empty())
        addStr(obj, "leave_animation", pt.leaveAnimation, a);
      obj.AddMember("initial_stage", pt.initialStage, a);
      obj.AddMember("walking_stage", pt.walkingStage, a);
      obj.AddMember("arrived_stage", pt.arrivedStage, a);
      obj.AddMember("pose_stage", pt.poseStage, a);
      if(!pt.gestures.empty()) {
        Json gArr(rapidjson::kArrayType);
        Json rArr(rapidjson::kArrayType);
        for(const auto& g : pt.gestures) {
          addStrRaw(gArr, g.animation, a);
          rArr.PushBack(g.resetTimer, a);
          }
        obj.AddMember("gestures", std::move(gArr), a);
        obj.AddMember("gesture_reset_timers", std::move(rArr), a);
        }
      if(pt.portal) {
        addStr(obj, "portal_event_function", pt.portal->function, a);
        obj.AddMember("portal_excluded_guild", pt.portal->excludedGuild, a);
        obj.AddMember("portal_trigger_roll", pt.portal->triggerRoll, a);
        obj.AddMember("portal_roll_range", pt.portal->rollRange, a);
        obj.AddMember("portal_raven_dead", pt.portal->ravenDead, a);
        obj.AddMember("portal_world", pt.portal->world, a);
        }
      if(!pt.perceptions.empty())
        addStr(obj, "perceptions_hook", pt.perceptions, a);
      arr.PushBack(std::move(obj), a);
      }
    }

  // Export declarative state/wake/window metadata for stock ZS_* states not already captured as Mob/Point activities
  for(const auto& meta : kStockRoutineStates) {
    const std::string cid = "base_gothic:" + sanitizeLocalId(meta.state, "state");
    if(!seenIds.insert(cid).second)
      continue;
    Json obj(rapidjson::kObjectType);
    addStr(obj, "id", cid, a);
    addStr(obj, "kind", meta.kind, a);
    if(meta.scheme[0] != '\0')
      addStr(obj, "scheme", meta.scheme, a);
    if(meta.requiredItem[0] != '\0')
      addStr(obj, "required_item", meta.requiredItem, a);
    if(meta.timerSeconds > 0)
      obj.AddMember("timer_seconds", meta.timerSeconds, a);
    if(meta.minStateTime > 0)
      obj.AddMember("min_state_time", meta.minStateTime, a);
    if(meta.wakeKind[0] != '\0' && std::string_view(meta.wakeKind) != "none")
      addStr(obj, "wake_kind", meta.wakeKind, a);
    if(meta.windowStartAivar >= 0)
      obj.AddMember("monster_window_start_aivar", meta.windowStartAivar, a);
    if(meta.windowEndAivar >= 0)
      obj.AddMember("monster_window_end_aivar", meta.windowEndAivar, a);
    arr.PushBack(std::move(obj), a);
    }

  doc.AddMember("activities", std::move(arr), a);

  // Export MobSI scheme -> BodyState map from script MOB_SIT / MOB_LIE / MOB_CLIMB / MOB_NOTINTERRUPTABLE
  {
    std::vector<std::pair<std::string, int32_t>> pairs;
    splitSchemesIntoMap(readScriptString(ctx.script, "MOB_SIT"),              int32_t(BS_SIT),           pairs);
    splitSchemesIntoMap(readScriptString(ctx.script, "MOB_LIE"),              int32_t(BS_LIE),           pairs);
    splitSchemesIntoMap(readScriptString(ctx.script, "MOB_CLIMB"),            int32_t(BS_CLIMB),         pairs);
    splitSchemesIntoMap(readScriptString(ctx.script, "MOB_NOTINTERRUPTABLE"), int32_t(BS_MOBINTERACT),   pairs);
    if(!pairs.empty()) {
      Json sbObj(rapidjson::kObjectType);
      std::unordered_set<std::string> seenSchemes;
      for(const auto& [scheme, bs] : pairs) {
        if(!seenSchemes.insert(scheme).second)
          continue;
        Json k(scheme.data(), rapidjson::SizeType(scheme.size()), a);
        Json v(bs);
        sbObj.AddMember(std::move(k), std::move(v), a);
        }
      doc.AddMember("scheme_bodystates", std::move(sbObj), a);
      }
    }

  writeJsonCompact(out / "data" / "activities.json", doc);
  }

} // namespace BaseGothicRoutines
