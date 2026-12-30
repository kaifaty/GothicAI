#pragma once

// The society stand's core (docs/society-sim.md, «Интерфейсы → 2. Ядро на C++»): a world of events over the
// engine's `society-world` export (v1, v2 or v3). It plays every NPC by its routine only, with the engine's rules
// measured against the npc-day-parity journal (scripts/society_parity.py). With a config file (data/society/
// config.json, «Файл настройки») people also have needs: levels that fall with game time and rise with what the
// routine has them do. With the config's `decisions` section and a policy that decides (teacher, random), a person
// chooses what to do at decision points from a menu with masks (docs/society-sim.md, «Решения»); the routine policy
// asks nothing, and the run is the routine-only one.
// Folder rule (README.md here): the standard library and rapidjson only, nothing from the engine.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "eventqueue.h"
#include "social.h"

namespace Society {

// Integer game seconds since day 0, 00:00. Routine bounds in the export are minutes of the day.
using Time = int64_t;
// Compact game seconds inside hot per-NPC State (~68 game years; -1 unset, INT32_MAX never).
using SimTime = int32_t;
using Seq = uint32_t;
constexpr Time    DaySeconds   = 24*60*60;
constexpr SimTime NoSimTime    = -1;
constexpr SimTime NeverSimTime = std::numeric_limits<SimTime>::max();

constexpr uint32_t NoPoint = 0xFFFFFFFFu;
constexpr uint16_t NoKind  = 0xFFFFu;
constexpr uint16_t NoEntry = 0xFFFFu;
constexpr uint16_t NoState = 0xFFFFu;
constexpr uint32_t NoObject = 0xFFFFFFFFu;
constexpr uint32_t NoNpc    = 0xFFFFFFFFu;
constexpr uint32_t AbsentNpc = 0xFFFFFFFEu; // an owner named in the export who is not among its NPCs
constexpr uint32_t NoActSlot = 0xFFFFFFFFu;

// Walking time in game seconds for a path of `lengthCm`: the export gives the walk speed in cm per second of the
// world's tick and the clock runs `gameSecondsPerRealSecond` (14.5) game seconds per such second, so
// time = length / walk × clock, rounded to the nearest second.
Time travelSeconds(int64_t lengthCm, double walkCmPerS, double gameSecondsPerRealSecond);

// The engine's routine rules the core repeats (docs/society-sim.md, «Правила»), each measured on the npc-day-parity
// journal of a day of the whole world:
// - a state runs until its end (stateEndAt, Npc::endTime of the entry it was started for), not until the entry in
//   force changes; then the entry in force at that moment starts its state this long after: the old state ends at
//   its loop's next tick and the new one starts at the next routine tick (median of 1552 changes of people: 19 s);
constexpr Time StartDelay   = 20;
// - a state with a follow-on (FollowStates) passes to it this long after the NPC stands at the entry's point:
//   ZS_GotoBed uses the bed and starts ZS_Sleep;
constexpr Time SettleDelay  = 15;
// - an NPC without a routine runs its start_aistate with an end four hours on (Npc::tickRoutine), then starts it
//   again: a monster's ZS_MM_AllScheduler picks its state anew every four hours from the start;
constexpr Time StartStateSeconds = 4*60*60;
// - the routine states walk to the entry's point only when it is farther than TA_DIST_SELFWP_MAX (5 m, the scripts'
//   `if (Npc_GetDistToWP(self,self.wp) > TA_DIST_SELFWP_MAX) AI_GotoWP`): a nearer point is done where it stands.
constexpr int64_t NearPointCm = 500;
// - a state done at a freepoint takes the nearest free one of its name within this distance of where the NPC stands
//   (World::findFreePoint, WayMatrix::distanceThreshold): with decisions a routine's user holds that place (Sim's
//   routine places, docs/society-sim.md «Решения»), as it holds a mobsi of its point.
constexpr int64_t FreePointCm = 800;

// A state the engine passes to by itself once the NPC is at its point (the scripts start it with AI_StartState).
struct FollowState { const char* from; const char* to; };
inline constexpr FollowState FollowStates[] = {{"ZS_GOTOBED","ZS_SLEEP"}};
// The monster dispatcher: its state is the first window of the NPC's `mm_schedule` that holds the hour.
inline constexpr const char* MmScheduler = "ZS_MM_ALLSCHEDULER";

// The config file (docs/society-sim.md, «Файл настройки»), format "society-config" version 1: the needs, what each
// ZS_* state does to them, the kinds of objects (loaded and checked only: С3's next step uses them) and the traits.
// Every rate is per game second here; the file gives hours. Lists keep the file's order: need = index in needs[].
enum class StateKind : uint8_t { Free = 0, Anchor = 1 };
// Where a kind of object is done besides its schemes and freepoints: at any waynet point outside rooms, at any point of
// a room the NPC or its guild owns, at the points of places of places.json (a tavern: anyone may eat there).
enum class KindAt : uint8_t { Listed = 0, Outdoors = 1, OwnRooms = 2, Places = 3 };

struct Config {
  bool        loaded  = false;               // a file was given
  int         version = 0;
  uint64_t    hash    = 0;                   // FNV-1a 64 of its bytes
  uint64_t    resolvedHash = 0;              // includes the bytes of the loaded cards, protected list and places
  size_t      bytes   = 0;

  struct Needs {
    std::vector<std::string> id, name;
    std::vector<double>      decay;          // per game second: 1 / empty_hours / 3600
    std::vector<double>      low, critical;  // thresholds: low at or below `low`, critical at or below `critical`
    std::vector<double>      start;          // the level at the start of the run
    std::vector<uint8_t>     awakeOnly;      // decays only while not asleep (sleep)
    // The weight of the decay by guild: weightDefault[k] for a guild that is not listed.
    std::vector<double>      weightDefault;
    std::vector<std::unordered_map<uint32_t,double>> weightByGuild;
    size_t size() const { return id.size(); }
    } needs;

  // The ZS_* table, sorted by name: anchor or free, asleep, and the rise of each need per game second while the NPC
  // does the state standing: fill[row*needs + k] = 1 / fill_hours / 3600.
  struct States {
    std::vector<std::string> name;
    std::vector<uint8_t>     kind, asleep;
    std::vector<double>      fill;
    size_t size() const { return name.size(); }
    } states;

  // Kinds of objects: a mobsi scheme (exact) or a freepoint name prefix (the longest wins) -> kind; the state the
  // engine does there, the rise of the needs (as in States), how many at once and for how long. `at` (KindAt) places
  // it elsewhere too; `guilds`, when not empty, are the only guilds that may use the kind (sleeping on the ground).
  // A freepoint may belong to several kinds, a mobsi scheme to one.
  struct ObjectKinds {
    std::vector<std::string> id, state;
    std::vector<double>      fill;
    std::vector<uint32_t>    capacity, minutes;
    std::vector<uint8_t>     at;                      // KindAt
    std::vector<std::vector<std::string>> places;     // place ids for KindAt::Places
    std::vector<std::vector<uint32_t>> guilds;
    std::vector<std::string> scheme, prefix;          // sorted
    std::vector<uint16_t>    schemeKind, prefixKind;
    size_t size() const { return id.size(); }
    } objectKinds;

  // Decisions (docs/society-sim.md, «Решение: когда, из чего и что»): the menu, the masks and the teacher. Only with
  // the `decisions` section and needs; read but unused by a routine-only run.
  struct Decisions {
    bool        loaded = false;
    uint32_t    menu = 32;                   // K: options per decision, the routine included
    int64_t     travelLimit = 15*60;         // game seconds of walking to an option
    int64_t     minDwell = 10*60;            // game seconds a chosen activity lasts at least
    // Game seconds after a decision: a need in want that what the NPC does does not fill asks again (recheck_min,
    // optional, 60 by default: the teacher's window, over which the last decision was judged).
    int64_t     recheck = 60*60;
    bool        postsRelease = false;        // a critical need takes a guard off its post
    std::vector<std::string> postStates;     // ZS_* names; a trailing * is a prefix
    std::vector<uint32_t>    noNeedsGuilds;  // guilds without needs (and so without decisions)
    std::string protectedPath;               // data/society/protected.json, from the config's folder
    std::string placesPath;                  // the server's places.json, for kinds at places (taverns)
    std::unordered_map<std::string,uint32_t> guildNames; // a mobsi's owner_guild (GIL_*) -> the export's guild id
    // The teacher: drive D = (Σ weight·|1 − h|^n)^(1/m), its fall over `horizon` seconds, minus `travelCost` per
    // game second of walking; `inertia` for the activity in hand; softmax with `temperature` among the `top` best.
    double      n = 4, m = 2;
    int64_t     horizon = 60*60;
    double      travelCost = 0, inertia = 0, temperature = 0;
    uint32_t    top = 3;
    std::vector<double> weight;              // by need
    } decisions;

  // Traits: the card scales (characters.json) -> decay multipliers 1 + perPoint × (value − middle); an NPC without
  // a card has `middle` on every scale. Each person's decay of each need also gets its own noise, uniform in
  // ±noise, from the seed.
  std::vector<std::string> scales;           // the scales a card has, in the file's order
  int         middle = 3;
  double      noise  = 0;
  std::string cardsPath;                     // "" for none
  size_t      cards  = 0;                    // cards in that file
  struct TraitRule { uint16_t scale = 0; uint16_t need = 0; double perPoint = 0; };
  std::vector<TraitRule> traits;
  SocialConfig social;                       // optional `"social"` section (S6-a)
  };

struct SocietyPathsContractAccess;

// The world that does not change during a run: everything of the export (v1, v2 or v3), read once. Capacities are fixed.
// Every list keeps the export's order and ids: point = `waypoints[].id`, NPC = index in `npcs[]`, object =
// `objects[].id`, routine entry = index in the NPC's `routine[]`.
struct World {
  // Header.
  int         version = 0;                   // of the export: 1, 2 or 3
  std::string worldName, dataFingerprint, engineCommit, movementSource;
  int64_t     startDay = 0;
  int32_t     startMinute = 0;
  double      clockRate = 0;                 // clock.game_seconds_per_real_second
  double      walkCmPerS = 0, runCmPerS = 0; // movement, cm per second of the world's tick
  uint64_t    exportHash = 0;                // FNV-1a 64 of the export's bytes
  size_t      exportBytes = 0;

  struct Points {
    std::vector<std::string>          name;
    std::vector<std::string>          room;      // v3 room name; "" for null or a v1/v2 export
    std::vector<std::array<float,3>>  pos;
    std::vector<uint8_t>              free;      // a freepoint (FP_*), not on the waynet
    std::vector<uint32_t>             graph;     // the waynet point: itself, or near_waypoint of a freepoint
    std::vector<int32_t>              graphCm;   // the straight segment to `graph`, 0 for a waynet point
    std::vector<uint32_t>             component; // the waynet component of `graph`
    size_t size() const { return name.size(); }
    } points;
  size_t freepoints = 0, components = 0;

  // The waynet as CSR: edges of point p are [edgeBegin[p], edgeBegin[p+1]) in the export's order.
  std::vector<uint32_t> edgeBegin, edgeTo;
  std::vector<int32_t>  edgeCm;

  struct Objects {
    std::vector<std::string>          vob, scheme, focus, ownerNpc, ownerGuild; // owners: "" for null
    std::vector<std::string>          room; // v3 room name; "" for null or a v1/v2 export
    std::vector<std::array<float,3>>  pos;
    std::vector<uint32_t>             waypoint;
    std::vector<uint8_t>              container;
    size_t size() const { return vob.size(); }
    } objects;
  size_t containers = 0, ownedObjects = 0;

  // v3: distinct room names used by points and objects, sorted; empty in v1/v2. Guild ownership is the room's
  // explicit assignment, not the private owner's guild. No ownership is "" / -1.
  struct Rooms {
    std::vector<std::string> name, ownerNpc;
    std::vector<int32_t>     ownerGuild;
    size_t size() const { return name.size(); }
    } rooms;

  struct Npcs {
    std::vector<std::string> id, key, name;
    std::vector<uint32_t>    guild, startPoint;
    std::vector<uint8_t>     person;
    // v2: the state run without a routine (start_aistate; NoState for none or a v1 export) and the NPC's own walk
    // speed (the world's median when the export has none).
    std::vector<uint16_t>    startState;
    std::vector<double>      walkCmPerS;
    std::vector<uint32_t>    scheduleBegin;  // n+1: mm_schedule windows of NPC i are [scheduleBegin[i], scheduleBegin[i+1])
    std::vector<uint32_t>    routineBegin;   // n+1: entries of NPC i are [routineBegin[i], routineBegin[i+1])
    // The day as the engine's Npc::currentRoutine() sees it, flat: from minute timelineMinute[k] of the day the
    // entry in force is timelineEntry[k], until the next change, cyclically over midnight. NPC i owns
    // [timelineBegin[i], timelineBegin[i+1]): one element (minute 0) when its entry never changes, none without
    // a routine.
    std::vector<uint32_t>    timelineBegin;
    std::vector<uint16_t>    timelineMinute, timelineEntry;
    size_t size() const { return id.size(); }
    } npcs;
  size_t people = 0;

  struct Routines {
    std::vector<uint16_t>    start, end;     // minutes of the day; end < start crosses midnight
    std::vector<uint16_t>    state;          // index in stateNames
    std::vector<uint32_t>    point;          // NoPoint for `waypoint: null`
    std::vector<std::string> pointName;
    size_t size() const { return start.size(); }
    } routines;
  size_t peopleEntries = 0, unresolvedEntries = 0;

  // The monster schedule (v2 `mm_schedule`): the state and its hours, in the order ZS_MM_AllScheduler checks them;
  // a start of -1 is the scripts' OnlyRoutine (always).
  struct Schedules {
    std::vector<uint16_t> state;
    std::vector<int16_t>  start, end;
    size_t size() const { return state.size(); }
    } schedules;

  uint16_t forageState = NoState;            // subsistence activity with no wage
  uint16_t offDutyState = NoState;           // free routine between guarded shifts
  std::vector<std::string> stateNames;       // ZS_* names, sorted
  std::vector<uint16_t>    followState;      // by state: its follow-on (FollowStates) or NoState
  uint16_t                 schedulerState = NoState; // ZS_MM_ALLSCHEDULER, when an NPC uses it

  // Precomputed S6-a social lookup indices (populated once in parseWorld(); zero per-decision string scans).
  struct SocialIndices {
    static constexpr uint16_t Missing = 0xFFFFu;
    enum ObjKindFlag : uint8_t {
      ObjSmalltalk    = 1u << 0,
      ObjConsumesMeal = 1u << 1, // eat_home || eat_campfire
      ObjEatTavern    = 1u << 2,
      };
    bool                 ready          = false;
    uint16_t             needFood       = Missing;
    uint16_t             needSocial     = Missing;
    uint16_t             needLeisure    = Missing;
    uint16_t             needSafety     = Missing;
    uint16_t             needWork       = Missing;
    uint16_t             scaleGreed     = Missing;
    uint16_t             scaleHonesty   = Missing;
    uint16_t             scaleCourage   = Missing;
    uint16_t             scaleTalk      = Missing;
    uint16_t             scalePushy     = Missing;
    uint16_t             scaleStrangers = Missing;
    uint16_t             talkState      = NoState;
    uint16_t             mealState      = NoState;
    std::vector<uint8_t> objectKindFlags;
    std::vector<uint8_t> stateIsFoodProd;
    } socialIdx;

  // The config and what it gives this world (empty without a file).
  Config                   config;
  std::vector<uint16_t>    stateRow;         // by state: its row in config.states, NoState when the table has none
  std::vector<uint64_t>    stateFillMask;    // by state: bit k set iff config.states.fill[stateRow[s]*needs + k] > 0 (for k < 64)
  std::vector<uint8_t>     npcCard;          // by NPC: 1 when characters.json has its card
  std::vector<uint8_t>     npcScale;         // [npc × scales]: the card's values, `middle` without a card
  std::vector<double>      npcDecay;         // [npc × needs]: decay per game second by traits and guild, before the
                                             // seed's noise; 0 for an NPC without needs and for a need not in use
  std::vector<uint8_t>     npcNeeds;         // by NPC: has needs: a person, not of decisions.no_needs_guilds
  std::vector<uint16_t>    objectKind;       // by object: its kind (config.objectKinds) or NoKind
  std::vector<uint16_t>    pointKind;        // by point: a freepoint's kind by its prefix, or NoKind

  // What the decisions section gives this world (empty without it). The states of the object kinds the export lacks
  // (ZS_SLEEP_GROUND) are appended to stateNames, sorted among themselves, so the export's indices stay.
  std::vector<uint16_t>    kindState;        // by object kind: its state in stateNames
  std::vector<uint8_t>     statePost;        // by state: a guard's post (decisions.post_states)
  std::vector<uint8_t>     npcProtected;     // by NPC: in the protected list
  std::vector<uint8_t>     npcDecider;       // by NPC: a person with a routine, not protected, of a guild that decides
  std::vector<uint32_t>    objectOwnerNpc;   // by object: the private owner (NPC index), NoNpc, or AbsentNpc
  std::vector<int32_t>     objectOwnerGuild; // by object: the owning guild, -1 none, -2 a guild nobody here has
  std::vector<uint32_t>    pointOwnerNpc;    // by point: the same from its room
  std::vector<int32_t>     pointOwnerGuild;
  std::vector<uint8_t>     pointOutdoors;    // by point: a waynet point outside rooms
  // The places of options by waynet point, CSR, each with its kind: kinded objects at that point (objects[].waypoint);
  // kinded freepoints whose near_waypoint it is; the point itself when outdoors; points of owned rooms and of places
  // whose waynet point it is. Encoded by TargetPoint.
  std::vector<uint32_t>    targetBegin, targets;
  std::vector<uint16_t>    targetKind;
  // The places a routine's user may hold where it stands, by point, CSR, nearest first, each with its kind (listed
  // kinds only, encoded by TargetPoint): a freepoint is its own place; a waynet point has its kinded mobsi
  // (objects[].waypoint) and the kinded freepoints within FreePointCm of it.
  std::vector<uint32_t>    spotBegin, spots;
  std::vector<uint16_t>    spotKind;
  // Needs in use: [npc × needs] 1 when a way to fill the need (its routine's own states, or an option it may use) is
  // within the travel limit of a point of its routine (start_waypoint without one); a need without a way neither
  // falls nor counts. A need of zero decay (faith of guild weight 0) is in use and never falls. Empty without
  // decisions: every need is in use.
  std::vector<uint8_t>     needActive;
  // The needs not in use with the nearest way beyond the limit: content gaps, not a lower threshold.
  struct Unmet {
    uint32_t npc = 0;
    uint16_t need = 0;
    uint16_t kind = NoKind;        // the nearest way's kind, NoKind for none in the waynet component
    uint32_t point = 0xFFFFFFFFu;  // its place
    uint32_t object = 0xFFFFFFFFu; // its mobsi, or none
    int64_t  travel = -1;          // game seconds of walking from the nearest point of the routine
    };
  std::vector<Unmet>       unmet;
  double                   deciderWalk = 0;  // the fastest decider's walk, cm/s: the reach of the menu
  size_t                   protectedListed = 0, protectedFound = 0;
  double                   heuristicScale = -1.0; // -1 unset; >= 0 admissible Euclidean A* scale (cm / dist)

  void     computeHeuristicScale();
  Time     startTime() const { return Time(startDay)*DaySeconds+Time(startMinute)*60; }
  uint32_t entryCount(uint32_t npc) const { return npcs.routineBegin[npc+1]-npcs.routineBegin[npc]; }
  uint32_t entryIndex(uint32_t npc, uint16_t entry) const { return npcs.routineBegin[npc]+entry; }

  friend struct SocietyPathsContractAccess;
  };

// Reads the export (format "society-world", version 1, 2 or 3) and, when a path is given, the config file; throws
// std::runtime_error with the reason. Without a config, or with `"needs": []`, the run is the routine-only one byte
// for byte. The config's `cards` path is relative to the config's folder.
World loadWorld(const std::filesystem::path& exportPath, const std::filesystem::path& configPath = {});
World parseWorld(std::string_view json, std::string_view config = {}, const std::filesystem::path& configDir = {});
// Read-only routine clocks can be shared only when every input except identity is identical.
// Decisions, reservations and native/script effects never run on a representative.
struct DistrictResidents {
  std::vector<std::string> key;
  std::vector<uint32_t> clock, first, count;
  };
World parseRoutineDistrict(std::string_view json, DistrictResidents& residents);

// The routine entry in force at `t`, exactly as Npc::currentRoutine(requirePoint): the first entry (by start)
// whose [start, end) holds the time of day, an entry with end < start over midnight; otherwise the entry that
// ended last before it (the last of equal ends). requirePoint skips entries with `waypoint: null`.
uint16_t routineAt(const World& world, uint32_t npc, Time t, bool requirePoint = false);
// The entry in force at `t` and the time of its next change (Time max when it never changes), by the timeline.
uint16_t entryAt(const World& world, uint32_t npc, Time t, Time* nextChange = nullptr);
// When a state started at `t` for routine entry `entry` ends, as Npc::endTime: the entry's end today or tomorrow,
// whichever is next; an entry that does not hold `t` (a gap in the routine: the entry that ended last is in force)
// ends at the same time tomorrow, so its state runs a whole day. An entry ending at 00:xx with start < end ends
// tomorrow; start == end ends at midnight for 00:00, otherwise at once.
Time     stateEndAt(const World& world, uint32_t npc, uint16_t entry, Time t);
// The state an NPC without a routine runs at `t`: its start_aistate, or for ZS_MM_ALLSCHEDULER the first window of
// its mm_schedule whose start is OnlyRoutine (-1) or whose hours hold the time (Wld_IsTime(start,0,end,0)); the
// dispatcher itself when none does. NoState without a start_aistate.
uint16_t startStateAt(const World& world, uint32_t npc, Time t);

// --- Needs ---------------------------------------------------------------------------------------------------
// A person's level of need k is linear between the journal events that can change its rate (activity_started,
// travel_started, arrived, teleported: «отрезок»), held in 0..1. The rate on a segment is the NPC's own decay
// (none while asleep for an awake-only need) plus, standing, the rise its state gives. The moment a level crosses
// a threshold is found in advance and queued: no ticks. Zone: 0 above `low`, 1 low, 2 critical (at or below).
inline size_t needCount(const World& world) { return world.config.needs.size(); }
// The level per game second of a person with own decay `decay` doing `state` (NoState for none).
double  needRate(const World& world, size_t need, double decay, uint16_t state, bool moving);
// The level at `t` of a segment that began at `since` with `level` and goes at `rate`, held in 0..1. One operation
// per statement: the same bits on every machine.
double  needLevelAt(double level, double rate, Time since, Time t);
uint8_t needZone(const World& world, size_t need, double level);
// The first whole second after `now` at which a segment's zone leaves `zone`; Time max when it never does.
Time    needCrossing(const World& world, size_t need, double level, double rate, Time since, uint8_t zone, Time now);

namespace detail {

inline uint64_t mixKey64(uint64_t k) noexcept {
  k ^= k>>30;
  k *= 0xbf58476d1ce4e5b9ull;
  k ^= k>>27;
  k *= 0x94d049bb133111ebull;
  k ^= k>>31;
  return k;
  }

// Tombstone-free open-addressed flat hash map for uint64_t keys (0 alloc when empty, load <= 0.70).
template<class V>
struct FlatU64Map {
  static constexpr uint64_t EmptyKey = std::numeric_limits<uint64_t>::max();
  struct Slot {
    uint64_t key = EmptyKey;
    V        val{};
    };

  std::vector<Slot> slots;
  size_t            count = 0;
  size_t            mask  = 0;

  FlatU64Map() = default;
  FlatU64Map(const FlatU64Map&) = default;
  FlatU64Map& operator=(const FlatU64Map&) = default;
  FlatU64Map(FlatU64Map&& other) noexcept
    : slots(std::move(other.slots)), count(other.count), mask(other.mask) {
    other.count = 0;
    other.mask  = 0;
    }
  FlatU64Map& operator=(FlatU64Map&& other) noexcept {
    if(this!=&other) {
      slots = std::move(other.slots);
      count = other.count;
      mask  = other.mask;
      other.count = 0;
      other.mask  = 0;
      }
    return *this;
    }

  bool   empty() const noexcept { return count==0; }
  size_t size()  const noexcept { return count; }

  const V* findWithHash(uint64_t key, uint64_t probeHash) const noexcept {
    if(slots.empty())
      return nullptr;
    size_t idx = size_t(probeHash) & mask;
    for(;;) {
      const auto& s = slots[idx];
      if(s.key==key)
        return &s.val;
      if(s.key==EmptyKey)
        return nullptr;
      idx = (idx+1) & mask;
      }
    }

  const V* find(uint64_t key) const noexcept {
    return findWithHash(key,mixKey64(key)>>6);
    }

  std::pair<V*,bool> tryInsertWithHash(uint64_t key, const V& val, uint64_t probeHash) {
    if(slots.empty())
      rehash(16);
    else if((count+1)*10>slots.size()*7)
      rehash(slots.size()*2);
    size_t idx = size_t(probeHash) & mask;
    for(;;) {
      auto& s = slots[idx];
      if(s.key==key)
        return {&s.val,false};
      if(s.key==EmptyKey) {
        s.key = key;
        s.val = val;
        ++count;
        return {&s.val,true};
        }
      idx = (idx+1) & mask;
      }
    }

  std::pair<V*,bool> tryInsert(uint64_t key, const V& val) {
    return tryInsertWithHash(key,val,mixKey64(key)>>6);
    }

  void rehash(size_t newCap) {
    std::vector<Slot> next(newCap);
    const size_t newMask = newCap-1;
    for(const auto& s:slots) {
      if(s.key==EmptyKey)
        continue;
      size_t idx = size_t(mixKey64(s.key)>>6) & newMask;
      while(next[idx].key!=EmptyKey)
        idx = (idx+1) & newMask;
      next[idx] = s;
      }
    slots = std::move(next);
    mask  = newMask;
    }
  };

// Pointer-stable chunked slab (0 alloc when empty; deep-copied on Sim/Paths copy).
template<class T, size_t BlockCap = 64>
struct ChunkedSlab {
  struct Block {
    std::array<T,BlockCap> items;
    };
  std::vector<std::unique_ptr<Block>> blocks;
  uint32_t                            count = 0;

  ChunkedSlab() = default;
  ChunkedSlab(ChunkedSlab&& other) noexcept
    : blocks(std::move(other.blocks)), count(other.count) {
    other.count = 0;
    }
  ChunkedSlab& operator=(ChunkedSlab&& other) noexcept {
    if(this!=&other) {
      blocks = std::move(other.blocks);
      count  = other.count;
      other.count = 0;
      }
    return *this;
    }
  ChunkedSlab(const ChunkedSlab& other) {
    copyFrom(other);
    }
  ChunkedSlab& operator=(const ChunkedSlab& other) {
    if(this!=&other) {
      ChunkedSlab tmp(other);
      *this = std::move(tmp);
      }
    return *this;
    }

  size_t size() const noexcept { return size_t(count); }
  size_t blockCount() const noexcept { return blocks.size(); }

  std::pair<uint32_t,const T*> emplace(T&& item) {
    const uint32_t idx    = count;
    const size_t   blkIdx = size_t(idx)/BlockCap;
    const size_t   off    = size_t(idx)%BlockCap;
    if(blkIdx==blocks.size())
      blocks.push_back(std::make_unique<Block>());
    T& dst = blocks[blkIdx]->items[off];
    dst = std::move(item);
    ++count;
    return {idx,&dst};
    }

  const T* get(uint32_t idx) const noexcept {
    if(idx>=count)
      return nullptr;
    const size_t blkIdx = size_t(idx)/BlockCap;
    const size_t off    = size_t(idx)%BlockCap;
    return &blocks[blkIdx]->items[off];
    }

  void copyFrom(const ChunkedSlab& other) {
    blocks.reserve(other.blocks.size());
    for(size_t b=0; b<other.blocks.size(); ++b) {
      auto blk = std::make_unique<Block>();
      const size_t base = b*BlockCap;
      const size_t end  = std::min(size_t(other.count),base+BlockCap);
      for(size_t i=base; i<end; ++i)
        blk->items[i-base] = other.blocks[b]->items[i-base];
      blocks.push_back(std::move(blk));
      }
    count = other.count;
    }
  };

struct PathHeapNode {
  double   f   = 0.0;
  int64_t  g   = 0;
  uint32_t idx = 0;
  };

struct SearchScratch {
  std::vector<uint32_t>     previous;
  std::vector<uint32_t>     stamp;
  std::vector<int64_t>      dist;
  std::vector<PathHeapNode> heap;
  uint32_t                  round = 0;
  };

} // namespace detail

// Length in cm of the shortest walk between two points over the waynet (a freepoint through its near_waypoint and
// a straight segment); -1 when they are in different components. Admissible A*, cached by the pair of waynet points.
class Paths {
  public:
    Paths() = default;
    explicit Paths(const World& world);
    int64_t length(uint32_t from, uint32_t to);
    // The points of that walk in order, both ends included; empty when there is none. For the marks' positions.
    const std::vector<uint32_t>& route(uint32_t from, uint32_t to);
    // Where a walk from `from` to `to` is after `fraction` (0..1) of its length; integer cm summed as length() does.
    struct Sample {
      std::array<float,3> at;
      uint32_t from, to;
      };
    Sample sample(uint32_t from, uint32_t to, double fraction);
    std::array<float,3> along(uint32_t from, uint32_t to, double fraction) { return sample(from,to,fraction).at; }
    size_t  cached() const { return cache.size(); }
    size_t  searches() const { return searchCount; }

    struct CachedRoute {
      std::vector<uint32_t> points;
      std::vector<int64_t>  prefixCm;
      int64_t               totalCm = 0;
      };

  private:
    friend struct SocietyPathsContractAccess;
    using RouteSlab = detail::ChunkedSlab<CachedRoute,64>;

    const CachedRoute& routeEntry(uint32_t from, uint32_t to);
    int64_t search(uint32_t from, uint32_t to, std::vector<uint32_t>* points = nullptr);

    const World*                 world = nullptr;
    double                       heuristicScale = 0.0;
    detail::FlatU64Map<int64_t>  cache;
    detail::FlatU64Map<uint32_t> routeMap;
    RouteSlab                    routeSlab;
    detail::SearchScratch        scratch;
    std::vector<uint32_t>        walk;
    size_t                       searchCount = 0;
  };

enum class EventKind : uint8_t {
  RoutineEntry      = 1, // a = state, b = the entry's point (NoPoint for null)
  TravelStarted     = 2, // a = from, b = to, c = arrival time
  Arrived           = 3, // a = point, b = where the walk began
  ActivityStarted   = 4, // a = state, b = the point it starts at (NoPoint on the way), reason
  Teleported        = 5, // a = from (NoPoint at the start), b = to, reason
  NeedThreshold     = 6, // a = need, b = threshold (1 low, 2 critical), c = the state being done, reason = direction
  // Decisions (journal v4), each with the option's kind (NoKind for the routine), point and object (NoObject):
  DecisionRequested = 7, // a = options in the menu, b = of them allowed, c = social action mask (journal.h); reason = the causes (Cause bits)
  ActionChosen      = 8, // a = kind, b = point, c = object; reason = who chose (Chooser)
  ActionFailed      = 9, // a = kind, b = point, c = object; reason = FailReason
  ActivityFinished  = 10,// a = kind, b = point, c = object; reason = FinishReason
  // A place the routine uses (journal v5, only with decisions): the NPC stands at it doing its kind's state, or lets it
  // go; a = kind, b = point, c = object (NoObject for a freepoint). Places count the routine's users as they count the
  // chosen activities.
  PlaceHeld         = 11,
  PlaceReleased     = 12,
  // S6-a social simulation events (journal v7, emitted only when social.enabled == true):
  SocialProposed    = 13, // a = SocialAction, b = targetNpc, c = point
  SocialResponded   = 14, // reason = 1 accept / 0 decline, a = SocialAction, b = fromNpc, c = pairId
  SocialPaired      = 15, // reason = 0 start / 1 finish / 2 join, a = SocialAction, b = partnerNpc, c = point
  GossipPassed      = 16, // reason = BeliefKind, a = toNpc, b = subject, c = strength
  TradeDone         = 17, // reason = SocialAction (BuyMeal/BuyFood/SellGoods), a = merchantNpc, b = gold, c = food/goods
  HelpGiven         = 18, // reason = SocialAction (ShareFood/GiveCoin), a = toNpc, b = amount, c = 0
  TaskChanged       = 19, // reason = TaskStatus, a = taskId, b = TaskKind, c = targetNpc
  ConflictHappened  = 20, // reason = SocialAction (Argue/Accuse/Amends), a = targetNpc, b = amount, c = 0
  ShiftHandoff      = 21, // reason = beliefsTransferred, a = partnerNpc, b = dutyGroup, c = wagePaid
  StealHappened     = 22, // reason = 1 caught / 0 unseen, a = victimNpc, b = goldStolen, c = foodStolen
  PatchApplied      = 23, // reason = PatchKind, a = otherNpc, b = createdId/amount, c = 0
  PatchRejected     = 24, // reason = PatchRejectReason, a = PatchKind, b = 0, c = 0
  };

enum class ActivityReason : uint8_t {
  Entry      = 0, // a routine entry's state, StartDelay after the entry's start (at once at the start)
  StartState = 1, // start_aistate of an NPC without a routine, at the start and every StartStateSeconds
  FollowOn   = 2, // FollowStates: SettleDelay after the NPC stands at its entry's point
  Chosen     = 3, // a chosen option's state, before the walk to it
  Return     = 4, // the routine's state again after a chosen activity
  };

enum class NeedDirection : uint8_t {
  Down = 0, // fell to the threshold or below
  Up   = 1, // rose above it
  };

enum class TeleportReason : uint8_t {
  None           = 0,
  StartPlacement = 1, // the start: the NPC appears at start_waypoint
  OtherComponent = 2, // the target is in another waynet component: no walk exists
  };

// Why a decision is asked (bits of decision_requested's reason).
enum Cause : uint8_t {
  CauseStart          = 1,  // the run starts in a free entry
  CauseFreeEntry      = 2,  // the state of a free routine entry begins
  CauseNeedLow        = 4,  // a need fell to low in a free entry or a chosen activity
  CauseNeedCritical   = 8,  // a need fell to critical in a free entry or a chosen activity
  CauseAnchorCritical = 16, // a need is critical in an anchor entry (it fell there, or the entry begins so)
  CauseFinished       = 32, // the chosen activity is over
  CauseForecast       = 64, // in a free entry a need would be critical during the next anchor entry
  CauseRecheck        = 128,// a need in want (critical in an anchor entry) that what the NPC does does not fill,
                            // decisions.recheck after its last decision (journal v6)
  };

enum class Chooser : uint8_t {
  Routine  = 0, // the only allowed option was the routine: the core takes it itself
  Teacher  = 1,
  Random   = 2,
  Net      = 3,
  External = 4,
  };

enum class FailReason : uint8_t {
  Taken       = 1, // full: an earlier choice of the same batch took the last place
  Interrupted = 2, // an anchor entry began on the way to it
  Evicted     = 3, // the place's routine user came to it while the NPC was on the way (journal v5)
  };

enum class FinishReason : uint8_t {
  Setpoint = 0, // its needs are at their setpoint (1)
  MaxTime  = 1, // its kind's longest time
  Switched = 2, // a decision chose something else
  Anchor   = 3, // an anchor entry (or a guard's post) began without a critical need
  Evicted  = 4, // the place's routine user came to it (journal v5)
  AboveLow = 5, // in an anchor entry: its needs that were low or critical are above low (journal v5; v4 wrote 0)
  };

const char* eventName(EventKind kind);

// One record of the journal; `entry` is the routine entry in force (NoEntry for an NPC without a routine).
struct Event {
  Time      time  = 0;
  uint32_t  npc   = 0;
  EventKind kind  = EventKind::RoutineEntry;
  uint8_t   reason = 0;
  uint16_t  entry = NoEntry;
  uint32_t  a = 0, b = 0;
  Time      c = 0;
  };

// --- Decisions -----------------------------------------------------------------------------------------------
// The menu of a decision (docs/society-sim.md, «Решения»): option 0 is the routine, always allowed; then up to K-1
// options to use an object of a kind in the config (a mobsi, a kinded freepoint, an outdoor point) within the travel
// limit, nearest first: the nearest allowed of every kind, the other allowed ones, then closed ones (mask 0).
constexpr size_t MenuSize = 32;

enum class OptionType : uint8_t { Routine = 0, Object = 1, Point = 2, Social = 3 };
enum class Access : uint8_t { Public = 0, Own = 1, Guild = 2, Other = 3 };

struct Option {
  OptionType   type         = OptionType::Routine;
  Access       access       = Access::Public;
  uint16_t     kind         = NoKind;   // config.objectKinds; NoKind for the routine or Social
  uint16_t     state        = NoState;  // what it does there (the routine's: its entry's state)
  uint32_t     point        = NoPoint;  // where it is done (the routine's: its entry's point)
  uint32_t     object       = NoObject;
  uint32_t     use          = 0;        // holders now, reservations included, without the deciding NPC
  Time         travel       = 0;        // game seconds until it stands there (a walk under way included)
  // Game seconds of the walk from the place back to the routine's point, as the routine's own walk is counted (0 for
  // the routine, for a point within NearPointCm, without a point or across components); FarBack beyond the reach of
  // the menu's waynet search from that point, which is longer than the travel limit and the teacher's window.
  Time         back         = 0;
  // S6-a social option payload (used only when type == OptionType::Social):
  SocialAction socialAction = SocialAction::None;
  uint32_t     targetNpc    = NoNpc;    // target resident or merchant
  uint8_t      payloadSlot  = 0;        // belief slot or task index
  int16_t      goldDelta    = 0;        // expected gold change for deciding NPC
  int8_t       foodDelta    = 0;        // expected foodStock change for deciding NPC
  bool         packForShift = false;    // eligible stock trip before the next known duty
  };

constexpr Time FarBack = std::numeric_limits<Time>::max();

// Flat arrays, `stride` = K slots per row: menu and mask [n, K], `count` options per row. The encoded features
// use the order in featureLayout(); option slots past `count` are zero.
struct DecisionBatch {
  size_t                stride = MenuSize;
  std::vector<uint32_t> npc;
  std::vector<uint8_t>  cause;        // by row: Cause bits
  std::vector<uint8_t>  count;        // by row: options in the menu
  std::vector<Option>   menu;         // [n, K]
  std::vector<uint8_t>  mask;         // [n, K]: 1 allowed
  std::vector<float>    own, options; // [n, F_s], [n, K, F_c]
  size_t size() const { return npc.size(); }
  void   clear() { npc.clear(); cause.clear(); count.clear(); menu.clear(); mask.clear(); own.clear(); options.clear(); }
  };

constexpr uint32_t FeatureVersion = 2;

struct FeatureLayout {
  size_t                   stride = MenuSize;
  size_t                   selfDim = 0;    // prefix of own[]: x_self
  size_t                   ctxDim = 0;     // middle slice of own[]: x_ctx
  size_t                   personaDim = 0; // suffix of own[]: x_persona (scales.size())
  std::vector<std::string> own, options;   // selfDim + ctxDim + personaDim == own.size()
  };

FeatureLayout featureLayout(const World& world);

struct Choice {
  uint32_t npc    = 0;
  uint16_t option = 0;
  Chooser  by     = Chooser::External;
  };

struct SimConfig {
  uint64_t seed = 0;
  // People decide (the config needs its `decisions` section): advance hands out the decision rows and act takes a
  // choice for each. Off, the routine decides as before, byte for byte.
  bool     decisions = false;
  // Record only TravelStarted, Arrived and Teleported in State::events (used by ResidentDistrict to avoid
  // allocating/buffering unused journal entries while keeping spatial tracking exact).
  bool     movementEventsOnly = false;
  uint32_t residentOffset = 0; // district-wide ID of native slot zero
  };

// A small generator of its own per world (xoshiro256**): part of the state and of every snapshot. The routine and
// the needs do not draw from it (each person's noise is a hash of the seed); the teacher and the random policy do.
struct Rng {
  std::array<uint64_t,4> s = {};
  void     seed(uint64_t seed);
  uint64_t next();
  double   unit();               // uniform in [0, 1)
  };

// What the queue holds: per NPC at most one routine change, one state end, one body event (an arrival or a
// follow-on state), one need event and one activity event in force; single-active events use 4-byte intrusive node
// handles (State::bodyHandle, needHandle, actHandle, recheckHandle) so replacements/cancels leave zero tombstones.

// Sparse payload for an NPC currently in Mode::Chosen (only ~4-11% of residents are chosen at any time).
struct ChosenActivity {
  uint32_t point  = NoPoint;
  uint32_t object = NoObject;
  SimTime  begin  = NoSimTime;                        // when it began at its place, NoSimTime on the way
  SimTime  minEnd = NeverSimTime;                     // its least time is over, NeverSimTime none
  SimTime  end    = NeverSimTime;                     // its end: setpoint, AboveLow, or longest time
  uint16_t kind   = NoKind;
  uint8_t  type   = 0;                                // OptionType
  uint8_t  finish = uint8_t(FinishReason::MaxTime);   // FinishReason at end
  };
static_assert(sizeof(ChosenActivity)==24,"ChosenActivity must stay 24 bytes");

enum NpcFlag : uint8_t {
  Moving       = 1,  // on the way: from `place` to `dest`, arrives at `arrive`
  AtStart      = 2,  // has not left the start placement yet
  PendingStart = 4,  // a routine entry's state waits for the decision asked at its start
  NeedMoving   = 8,  // moving flag of the currently open needs segment
  NeedInactive = 16, // before the first needs segment opens (rate is 0)
  Dead         = 32, // marked dead via syncActor(dead=true)
  Absent       = 64, // native resident exported to another region via exportTraveler()
  };

// What a decider does: its routine, a chosen activity (walking to it or at it), or a chosen activity just over,
// waiting for the decision of this same second.
enum class Mode : uint8_t { Routine = 0, Chosen = 1, Finished = 2 };

// Compact profile for a visiting traveler imported into a region's Sim (0 bytes when no guests are present).
struct Guest {
  enum Flag : uint8_t {
    Active   = 1u << 0,
    Person   = 1u << 1,
    HasNeeds = 1u << 2,
    Decider  = 1u << 3,
    };
  uint32_t            residentId = NoNpc;   // stable global ResidentId across regions
  uint32_t            guild      = 0;
  float               walkCmPerS = 113.1f;
  uint32_t            goalPoint  = NoPoint; // target waypoint in this region (stay point or next border gate)
  uint16_t            goalState  = NoState; // state performed at goalPoint
  uint8_t             flags      = 0;       // Guest::Flag
  uint8_t             needMask   = 0;       // active need bitmask (up to 8 needs)
  uint64_t            noiseSeed  = 0;       // preserves personal trait decay noise across regions
  std::array<float,8> baseDecay  = {};      // base decay per need before trait noise
  };

// Transfer packet carried across a region border by exportTraveler / importTraveler / returnHome.
struct Traveler {
  std::vector<FoodUnit> foodDates, cargoDates;
  int32_t foodLifetime = 0;
  uint32_t             residentId = NoNpc;
  uint32_t             guild      = 0;
  float                walkCmPerS = 113.1f;
  uint8_t              flags      = 0;      // Guest::Flag (Person | HasNeeds | Decider)
  uint8_t              needMask   = 0;
  uint8_t              needCount  = 0;
  uint16_t             goalState  = NoState;
  uint64_t             noiseSeed  = 0;
  std::array<float,8>  baseDecay  = {};
  std::array<double,8> needLevel  = {1,1,1,1,1,1,1,1};
  // S6-a Traveler v2 social payload (carries resources, mood/safety, active task & up to 4 freshest beliefs):
  bool                                   hasSocial   = false;
  int32_t                                gold        = 0;
  uint8_t                                foodStock   = 0;
  uint8_t                                goodsStock  = 0;
  uint8_t                                foodCargo   = 0;
  int16_t                                mood        = 0;
  uint16_t                               safety      = 10000;
  uint8_t                                beliefCount   = 0;
  std::array<BeliefSlot,TravelerBeliefs> beliefs       = {};
  uint64_t                               taskWorldHash = 0; // source world exportHash for activeTask destination validation
  Task                                   activeTask    = {};
  };

// Strict Society Lab only. Integer units preserve split intervals and partial gathering.
struct Energy {
  static constexpr int64_t Scale=2880, Initial=16800*Scale, Capacity=33600*Scale;
  int64_t reserve=Initial, minimum=Initial, spent=0, intake=0, overflow=0, unmet=0;
  Time last=0, lastMeal=-1, maxGap=0, lowSeconds=0;
  // Four ticks per empty second, one tick recovered per second above one reference day.
  static constexpr Time LevelTicks=4*6*3600, MaxTicks=7*LevelTicks;
  Time depletionTicks=0;
  uint8_t workLevel=0; // lock the rate for the activity already under way
  uint8_t depletion() const { return uint8_t(depletionTicks/LevelTicks); }
  };

// The changing state: arrays by field (SoA), indices only, no pointers; capacities fixed by makeSim.
// Compact hot layout: 32-bit game seconds and queue sequence numbers; needDecay and needRate are derived on demand
// from World::npcDecay, seed, needState and NeedMoving/NeedInactive flags; needZones packs 2 bits per need.
struct State {
  std::vector<Energy> energy; // optional, indexed by native slot
  Time                  now = 0;
  uint64_t              seq = 0;       // total events ever pushed (seq - processed == queue.size())
  Seq                   queueSeq = 0;  // 32-bit sequence counter for Pending::seq, rebased before wrap
  Rng                   rng;
  EventQueue            queue;         // 2-level timing wheel by (time, seq)
  std::vector<uint32_t> place;         // the point it stands at, or the walk's start while Moving
  std::vector<uint32_t> dest;          // the walk's end, NoPoint when not Moving
  std::vector<SimTime>  depart;        // when the walk began, while Moving
  std::vector<SimTime>  arrive;        // when it arrives, while Moving
  std::vector<uint32_t> bodyHandle;    // node index + 1 of the body event in force, 0 for none
  std::vector<uint16_t> entry;         // routine entry in force (Npc::currentRoutine), NoEntry
  std::vector<uint16_t> stateEntry;    // the entry whose state is done and whose point it goes to, NoEntry
  std::vector<SimTime>  stateEnd;      // when that state ends (stateEndAt; four hours on for start_aistate)
  std::vector<uint16_t> state;         // ZS_* being done (index in World::stateNames), also on the way, as the engine
  std::vector<SimTime>  stateStart;    // when that state began
  std::vector<uint8_t>  flags;         // NpcFlag
  // Needs, only with a config that has them (empty otherwise), [npc × needs] or by NPC:
  std::vector<double>   needLevel;     // [npc × needs]: the level at needSince
  std::vector<uint8_t>  needZones;     // [npc × ceil(needs/4)]: 2 bits per need, the zone the journal last gave
  std::vector<uint16_t> needState;     // by NPC: state of the currently open needs segment
  std::vector<SimTime>  needSince;     // by NPC: when its segment began
  std::vector<uint32_t> needHandle;    // by NPC: node index + 1 of its need event in force, 0 for none
  std::vector<SimTime>  needAt;        // by NPC: that event's time (never later than the first crossing)
  // Decisions, only with SimConfig::decisions (empty otherwise), by NPC unless said:
  std::vector<uint8_t>        mode;          // Mode
  std::vector<uint8_t>        want;          // Cause bits asked at this second, 0 for none
  std::vector<uint8_t>        deferred;      // Cause bits held until the chosen activity's least time is over
  std::vector<uint32_t>       actSlot;       // index in chosenActs while Mode::Chosen, NoActSlot otherwise
  std::vector<ChosenActivity> chosenActs;    // sparse pool of active chosen activities
  std::vector<uint32_t>       freeActSlots;  // recycled indices in chosenActs
  std::vector<uint32_t>       actHandle;     // node index + 1 of its activity event in force, 0 for none
  std::vector<uint32_t>       recheckHandle; // node index + 1 of its recheck event in force, 0 for none
  std::vector<uint16_t> objectUse;     // by object: holders — the routine's users, chosen activities, reservations
  std::vector<uint16_t> pointUse;      // by point: the same
  std::vector<uint32_t> routineTarget; // the place the routine uses now (World::targets' encoding), NoObject for none
  std::vector<uint16_t> routineKind;   // that place's kind
  std::vector<uint8_t>  routineWait;   // 1: doing a kind's state at its entry's point, every place full of the routine's
                                       // users; it takes one as it goes free
  std::vector<SimTime>  forecastFor;   // the start of the anchor entry a forecast decision was asked for, NoSimTime none
  std::vector<SimTime>  lastDecisionAt;// per-NPC time of the last settled decision, NoSimTime when none yet
  std::vector<uint32_t> asked;         // NPCs with `want`, in the order asked
  DecisionBatch         batch;         // the rows handed out and not answered yet
  uint64_t              decisions = 0;
  std::vector<Event>    events;        // the journal since the last drainEvents
  uint64_t              processed = 0, emitted = 0;
  // Visiting travelers and sparse border travel goals (empty / 0 bytes when unused):
  std::vector<Guest>                    guests;      // slots [world->npcs.size(), place.size())
  std::vector<uint32_t>                 freeGuests;  // recycled guest slot indices (>= world->npcs.size())
  std::unordered_map<uint32_t,uint32_t> guestSlotByResId; // active guest residentId -> local slot
  std::unordered_map<uint32_t,uint32_t> travelGoals; // native slot -> override goal waypoint (e.g. border gate)
  // S6-a social simulation state (empty / 0 bytes when config.social.enabled == false):
  SocialState                           social;
  };

inline size_t  needZoneStride(size_t needs) { return (needs+3)/4; }
inline uint8_t getNeedZone(const State& s, size_t needs, uint32_t npc, size_t k) {
  const size_t stride = needZoneStride(needs);
  return uint8_t((s.needZones[size_t(npc)*stride+(k>>2)] >> ((k&3)*2)) & 3u);
  }
inline void    setNeedZone(State& s, size_t needs, uint32_t npc, size_t k, uint8_t z) {
  const size_t stride = needZoneStride(needs);
  auto& byte = s.needZones[size_t(npc)*stride+(k>>2)];
  const uint8_t shift = uint8_t((k&3)*2);
  byte = uint8_t((byte & ~(3u<<shift)) | ((z&3u)<<shift));
  }

inline const ChosenActivity* chosenActivity(const State& s, uint32_t npc) noexcept {
  const uint32_t slot = s.actSlot[npc];
  return slot==NoActSlot ? nullptr : &s.chosenActs[slot];
  }
inline ChosenActivity* chosenActivity(State& s, uint32_t npc) noexcept {
  const uint32_t slot = s.actSlot[npc];
  return slot==NoActSlot ? nullptr : &s.chosenActs[slot];
  }
inline ChosenActivity& allocChosenActivity(State& s, uint32_t npc) {
  uint32_t slot = s.actSlot[npc];
  if(slot==NoActSlot) {
    if(!s.freeActSlots.empty()) {
      slot = s.freeActSlots.back();
      s.freeActSlots.pop_back();
      } else {
      slot = uint32_t(s.chosenActs.size());
      s.chosenActs.emplace_back();
      }
    s.actSlot[npc] = slot;
    }
  s.chosenActs[slot] = ChosenActivity{};
  return s.chosenActs[slot];
  }
inline void freeChosenActivity(State& s, uint32_t npc) noexcept {
  const uint32_t slot = s.actSlot[npc];
  if(slot==NoActSlot)
    return;
  s.chosenActs[slot] = ChosenActivity{};
  s.actSlot[npc] = NoActSlot;
  s.freeActSlots.push_back(slot);
  if(s.freeActSlots.size()==s.chosenActs.size()) {
    s.chosenActs.clear();
    s.freeActSlots.clear();
    }
  }

struct Snapshot {
  State state;
  uint32_t version = 1;
  uint64_t worldHash = 0;
  uint64_t configHash = 0;
  uint64_t seed = 0;
  const World* syntheticWorld = nullptr; // in-memory worlds have no export hash
  };

// Options by waynet point within the menu's reach (the fastest decider walking the travel limit), nearest first:
// a bounded Dijkstra over the waynet once per point, then the places of World::targets. A pure function of the world,
// outside the snapshot.
class Nearby {
  public:
    Nearby() = default;
    explicit Nearby(const World& world);
    struct Item { int32_t cm; uint32_t target; uint16_t kind; };
    struct KindItem { int32_t cm; uint32_t target; uint32_t rank; };
    struct PointSlot { uint32_t point = NoPoint; int32_t cm = -1; };
    struct Index {
      std::vector<Item>      items;
      std::vector<uint32_t>  kindBegin;
      std::vector<KindItem>  kindItems;
      std::vector<PointSlot> pointSlots;
      uint32_t               pointMask = 0;
      uint64_t               presentKindsMask = 0;

      int32_t findPointCm(uint32_t pt) const noexcept {
        if(pointSlots.empty())
          return -1;
        uint32_t i = uint32_t((uint64_t(pt)*0x9e3779b97f4a7c15ull)>>32) & pointMask;
        for(;;) {
          const auto& e = pointSlots[i];
          if(e.point==pt)
            return e.cm;
          if(e.point==NoPoint)
            return -1;
          i = (i+1) & pointMask;
          }
        }
      };
    const std::vector<Item>& at(uint32_t waynetPoint) { return indexAt(waynetPoint).items; }
    const Index&             indexAt(uint32_t waynetPoint);
    size_t built() const { return builtCount; }

  private:
    const World*                         world = nullptr;
    int64_t                              reach = 0;
    std::vector<Index>                   lists;
    std::vector<uint8_t>                 done;
    std::vector<int64_t>                 dist;
    std::vector<uint32_t>                stamp;
    std::vector<uint32_t>                visited;
    std::vector<std::pair<int64_t,uint32_t>> heap;
    uint32_t                             round = 0;
    size_t                               builtCount = 0;
  };

// World::targets: an object or a point.
constexpr uint32_t TargetPoint = 0x80000000u;
inline bool     targetIsPoint(uint32_t t) { return (t & TargetPoint)!=0; }
inline uint32_t targetId(uint32_t t) { return t & ~TargetPoint; }

// Derived reservation queues. One target may have several kinds with different capacities.
// Flat cache-contiguous storage (zero std::map/std::set RB-tree nodes) for O(1) slot updates,
// O(log N) waiter queries and fast memcpy-friendly Sim copies during multi-region PrepareLead.
struct FlatSortedIds {
  static constexpr uint32_t ChunkCap = 64;
  struct Chunk {
    uint32_t                      maxVal = 0;
    uint16_t                      count  = 0;
    std::array<uint32_t,ChunkCap> data{};
    };
  std::vector<Chunk> chunks;
  size_t             total = 0;

  bool     empty() const noexcept { return total==0; }
  size_t   size()  const noexcept { return total; }
  uint32_t front() const noexcept { return chunks.front().data[0]; }
  bool     insert(uint32_t v);
  bool     erase(uint32_t v);
  uint32_t lowerBoundExcept(uint32_t minVal, uint32_t skip) const noexcept;
  size_t   memoryBytes() const noexcept { return chunks.capacity()*sizeof(Chunk); }
  };

struct SmallUintVec {
  static constexpr uint32_t InlineCap = 4;
  uint32_t              inlineData[InlineCap]{};
  uint32_t              inlineCount = 0;
  std::vector<uint32_t> spill; // non-empty iff size() > InlineCap

  bool            empty() const noexcept { return spill.empty() && inlineCount==0; }
  size_t          size()  const noexcept { return spill.empty() ? size_t(inlineCount) : spill.size(); }
  const uint32_t* data()  const noexcept { return spill.empty() ? inlineData : spill.data(); }
  uint32_t*       data()        noexcept { return spill.empty() ? inlineData : spill.data(); }
  const uint32_t* begin() const noexcept { return data(); }
  const uint32_t* end()   const noexcept { return data()+size(); }
  uint32_t        front() const noexcept { return data()[0]; }

  bool insertSorted(uint32_t v);
  bool eraseSorted(uint32_t v);
  bool pushUnique(uint32_t v);
  bool eraseUnordered(uint32_t v);
  };

struct PlaceIndex {
  struct WaiterSlot {
    uint32_t      target      = 0;
    uint16_t      kind        = 0;
    bool          alive       = false;
    bool          inAvailable = false;
    uint32_t      availPos    = 0;
    FlatSortedIds queue;
    };

  struct WaitLink {
    uint32_t slotIdx = 0;
    uint32_t next    = NoNpc;
    };

  static constexpr uint64_t packSlot(uint32_t target, uint16_t kind) noexcept {
    return (uint64_t(target)<<16) | uint64_t(kind);
    }

  std::vector<WaiterSlot>                     waiterPool;
  std::vector<uint32_t>                       freeWaiterSlots;
  std::unordered_map<uint64_t,uint32_t>       waiterBySlot;
  std::unordered_map<uint32_t,SmallUintVec>   waitersByTarget;
  std::vector<uint32_t>                       waitingHead;
  std::vector<WaitLink>                       waitLinks;
  std::vector<uint32_t>                       freeWaitLinks;
  std::unordered_map<uint32_t,SmallUintVec>   chosen;
  std::vector<uint32_t>                       available;

  void     clear();
  void     trim();
  void     addChosen(uint32_t target, uint32_t npc);
  void     removeChosen(uint32_t target, uint32_t npc);
  bool     hasChosen(uint32_t target) const noexcept;
  uint32_t firstChosen(uint32_t target) const noexcept;
  void     addWaiter(uint32_t npc, uint32_t target, uint16_t kind);
  void     removeWaiter(uint32_t npc);
  void     setSlotAvailable(uint32_t slotIdx, bool avail);
  uint32_t findFirstAvailableWaiter(uint32_t cursor, uint32_t except) const noexcept;
  size_t   memoryBytes() const noexcept;
  };

// Thread-safe immutable-world path and nearby caches shared across many Sim instances (regions)
// that run over the same World, avoiding per-region duplication of waynet/menu tables.
class SharedCaches {
  public:
    explicit SharedCaches(const World& world);
    int64_t                      length(uint32_t from, uint32_t to);
    const std::vector<uint32_t>& route(uint32_t from, uint32_t to);
    Paths::Sample                sample(uint32_t from, uint32_t to, double fraction);
    const std::vector<Nearby::Item>& nearbyAt(uint32_t waynetPoint) { return nearbyIndexAt(waynetPoint).items; }
    const Nearby::Index&             nearbyIndexAt(uint32_t waynetPoint);

  private:
    friend struct SocietyPathsContractAccess;
    static constexpr size_t ShardCount = 64;
    struct alignas(64) LengthShard {
      mutable std::shared_mutex   mu;
      detail::FlatU64Map<int64_t> table;
      };
    struct alignas(64) RouteShard {
      mutable std::shared_mutex                   mu;
      detail::FlatU64Map<uint32_t>                table;
      detail::ChunkedSlab<Paths::CachedRoute,64>  slab;
      };

    const Paths::CachedRoute& routeEntry(uint32_t from, uint32_t to);
    int64_t search(uint32_t from, uint32_t to, std::vector<uint32_t>* points = nullptr) const;

    const World*                            world = nullptr;
    uint64_t                                cacheId = 0;
    double                                  heuristicScale = 0.0;
    int64_t                                 reach = 0;
    std::array<LengthShard,ShardCount>      lengthShards;
    std::array<RouteShard,ShardCount>       routeShards;
    std::mutex                              nearbyMu;
    std::vector<Nearby::Index>              nearbyLists;
    std::unique_ptr<std::atomic<uint8_t>[]> nearbyDone;
  };

// Transient same-second memoization cache populated by buildBatchInPlace and teacher() and reused across
// same-second ActionFailed::Taken retry batches. Never serialized, left empty on Sim copy (0 bytes in PrepareLead),
// and released by trimTemporaryBuffers() (0 bytes in steady state).
struct SameSecondCache {
  struct ScoreItem {
    Time     travel    = 0;
    Time     back      = 0;
    double   baseScore = 0.0;
    uint16_t kind      = NoKind;
    uint16_t state     = NoState;
    };
  struct ScoreChunk {
    static constexpr uint32_t Cap = 8;
    ScoreItem items[Cap];
    uint32_t  count = 0;
    uint32_t  next  = NoNpc;
    };
  struct Entry {
    uint32_t npc          = NoNpc;
    Time     forecastRun  = -1;
    SimTime  needSince    = NoSimTime;
    uint16_t needState    = NoState;
    uint16_t entry        = NoEntry;
    uint16_t r0State      = NoState;
    uint8_t  flags        = 0; // NeedInactive | NeedMoving
    uint8_t  held         = 0;
    uint8_t  hasUnder     = 0;
    uint8_t  routineReady = 0;
    uint8_t  fixedWalk    = 0;
    Time     r0Travel     = 0;
    double   base         = 0.0;
    double   now[8]{};
    double   decay[8]{};
    double   under[8]{};
    double   routineRate[8]{};
    double   afterWalk[8]{};
    uint32_t scoreHead    = NoNpc;
    };

  Time                    at        = -1;
  size_t                  needWidth = 0;
  std::vector<uint32_t>   slotOf;
  std::vector<uint32_t>   touched;
  std::vector<Entry>      entries;
  std::vector<ScoreChunk> scoreChunks;

  SameSecondCache() = default;
  SameSecondCache(const SameSecondCache&) {}
  SameSecondCache& operator=(const SameSecondCache&) { clear(); return *this; }
  SameSecondCache(SameSecondCache&&) noexcept = default;
  SameSecondCache& operator=(SameSecondCache&&) noexcept = default;

  void clear() {
    for(uint32_t npc:touched)
      if(npc<slotOf.size())
        slotOf[npc] = NoNpc;
    touched.clear();
    entries.clear();
    scoreChunks.clear();
    at = -1;
    needWidth = 0;
    }
  void invalidate(uint32_t npc) noexcept {
    if(npc<slotOf.size())
      slotOf[npc] = NoNpc;
    }
  void release() {
    *this = SameSecondCache{};
    }
  };

// Optional stand trace. Menu counters refer to the bounded merchant search,
// not a second, omniscient search over all shops in the world.
struct MarketObservation {
  Time elapsed=0;
  uint32_t npc=NoNpc;
  const char* kind="";
  int64_t gold=0, homeGold=0, food=0, homeFood=0, cargo=0, critical=0, anchored=0;
  int64_t shops=0, closed=0, hostile=0, remote=0, noRoute=0, tooFar=0;
  int64_t stocked=0, price=0, travel=0, mealOffers=0, saleOffers=0, full=0, broke=0;
  uint32_t target=NoNpc;
  int64_t amount=0;
  const char* reason="";
  int64_t quota=0;
  uint32_t partner=NoNpc;
  Time storeTripSec=-1;
  int32_t maxStock=0;
  Time tripAge=-1;
  uint32_t tripSeller=NoNpc, tripPoint=NoPoint;
  int32_t tripPrice=0;
  uint64_t mealMenu=0;
  double foodBefore=-1, foodAfter=-1;
  };

// Stand-only census, including sellers outside the buyer's candidate set.
struct SellerObservation {
  int choice=-1;
  bool automatic=false;
  Option selected;
  uint64_t menu=0;
  Time elapsed=0, ahead=0, travel=-1;
  uint32_t buyer=NoNpc, seller=NoNpc, origin=NoPoint, point=NoPoint;
  int64_t distanceCm=-1, gold=0, homeGold=0, food=0, homeFood=0;
  double foodNeed=-1;
  int32_t stock=0, price=0, buyerAff=0, sellerAff=0;
  uint32_t bid=0, shortage=0;
  bool critical=false, anchored=false, candidate=false, inspected=false, quota=false;
  bool inactive=false, asleep=false, moving=false, hostile=false, remote=false;
  bool noRoute=false, tooFar=false, poor=false, empty=false, blockedAnchor=false, offered=false;
  };

struct PeerSettlement {
  Time elapsed;
  uint32_t buyer, seller;
  int32_t amount;
  const char* reason;
  };

struct JobObservation {
  Time elapsed;
  uint32_t worker, shop;
  const char* event;
  Time seconds;
  int32_t wage, gold;
  };

// Stand-only seller observations. Time is measured since receipt in this store,
// independent of physical expiry or the age of an input bought elsewhere.
struct PriceHistory {
  std::vector<Time> received;
  int today=0, yesterday=0;
  bool refused=false;

  bool surplus(Time now) const {
    return !received.empty() && now-received.front()>=DaySeconds/2 &&
           (refused || int(received.size())>yesterday);
    }
  };

// Stand-only trial. Freeze the last personal quote during the walk.
struct MealTrip {
  uint32_t seller=NoNpc, point=NoPoint;
  int32_t price=0;
  Time seen=0, age=-1;
  };

struct Cooking {
  int64_t removed=0;
  Time born=0;
  };

// Day runner only. A row closes the observed day and plans the following one.
struct DemandDay {
  uint32_t shop=0;
  Time day=0;
  int sold=0, shortfall=0, cash=0, closed=0, incoming=0;
  int shelf=0, reserve=0, dueLoss=0, committed=0, wallet=0, wage=0, net=0;
  int forecast=0, expected=0, target=0, ownCost=0, made=0;
  const char* action="pause";
  };

struct ShopDemand {
  int sold=0, cash=0, closed=0, incoming=0, target=0;
  bool own=false;
  int made=0;
  std::map<uint32_t,int> refused;
  std::array<int,3> sales{}, supply{};
  unsigned days=0;

  void close(DemandDay& row) {
    row.made = made;
    made = 0;
    own = false;
    row.sold = sold;
    row.incoming=incoming;
    row.cash=cash;
    row.closed=closed;
    for(const auto& item:refused)
      row.shortfall+=item.second;
    refused.clear();
    sold=cash=closed=incoming=0;
    sales[days%3]=row.sold+row.shortfall;
    supply[days%3]=row.incoming;
    ++days;
    const int n=int(std::min(days,3u));
    row.forecast=(sales[0]+sales[1]+sales[2]+n-1)/n;
    row.expected=(supply[0]+supply[1]+supply[2])/n;
    }
  };

enum class LocalOffers { First, Single, Nearby, Compare, Counter };

struct Sim {
  bool trackDemand=false, planDemand=false;
  std::map<uint32_t,ShopDemand> demand;
  std::vector<DemandDay> demandLog;
  struct PortTrader {
    int coins=300, lots=0;
    };
  std::array<PortTrader,2> traders{};
  bool portTrade=false, portHiring=false, portAdvance=false;
  int portOutstanding=0; // Single visiting buyer's advance, net of returned escrow.
  uint32_t portShop=NoNpc, nextPortShop=0;
  bool advanceExport=false, keepExportLot=true;
  Time exportDue=0;
  std::map<uint32_t,int> exportOrders; // One lot per producer. Bids encumber the purse until pickup.
  std::set<uint32_t> exportWorked;
  static constexpr int64_t ExportPurse = 600;
  int64_t exportBudget=-1; // Village trial: the visiting buyer never replenishes this purse.
  bool fieldShift=false; // Village trial: the shop owns the output of a paid field hour.
  bool skilledShift=false;
  bool depletionWork=false;
  bool planMeals=false, planLoad=false, packMeals=false;
  bool singlePortion=false;
  bool productMeals=false;
  int satietyPercent=100;
  int portionKcal=1000;
  struct ConsumedProducts { int count=0, kcal=0; };
  std::vector<ConsumedProducts> consumedProducts;
  bool mentoring=false;
  LocalOffers localOffers=LocalOffers::First;
  struct Renewal {
    uint32_t worker;
    bool quoted=false;
    };
  std::map<uint32_t,Renewal> renewals; // shop -> successful first hire on the current two-slot order
  std::map<std::pair<uint32_t,uint32_t>,uint32_t> fieldWork; // employer and field -> unfinished lot
  bool matchedPay=false;
  uint8_t shiftRations=0;
  std::map<uint32_t,std::vector<FoodUnit>> shiftEscrow; // worker -> portions held until settlement
  std::map<std::pair<FoodStore,uint32_t>,std::vector<uint32_t>> rationOwners;
  std::map<std::pair<FoodStore,uint32_t>,std::vector<uint16_t>> rationKcal; // Undated village products in FIFO order.
  bool pantryTrial=false, soloPantry=false;
  uint16_t hearthKind=NoKind;
  std::vector<Cooking> cooking;
  // Optional day-runner experiments, disabled by empty vectors.
  struct {
    uint32_t shop=NoNpc, point=NoPoint, relief=NoNpc;
    bool eveningShift=false; // Posted hours are independent of actual attendance.
    Time seconds=0, remainder=0;
    Time opening=0, creditedUntil=0, lastAttendance=0;
    int reserved=0;
    // Round cumulative attendance up per worker so an exit loses no fraction.
    std::array<Time,2> carry{599,599};
    } counter;
  std::vector<uint8_t> civicSellers;
  std::vector<Time> nextRelief;
  std::vector<Time> nextMealAid;
  int64_t reliefCredit=0; // Unspent levy allowance, already included in treasuryGold.
  bool earlyMeal=false; // Village lab only, like the remembered trips below.
  std::vector<MealTrip> mealTrips;
  std::vector<PriceHistory> directPrices, shelfPrices;
  std::vector<SocialFlows> flows; // Optional stand diagnostics, outside checkpoints and decision state.
  bool traceMarket=false;
  std::vector<MarketObservation> marketObservations;
  uint32_t traceBuyer=NoNpc;
  uint64_t buyerMenu=0, pendingMealMenu=0;
  std::vector<SellerObservation> sellerObservations;
  Paths sellerPaths; // Never warm or evict policy routes with diagnostic queries.
  std::vector<JobObservation> jobObservations;
  std::vector<PeerSettlement> peerSettlements;
  const World*    world  = nullptr;
  SharedCaches*   shared = nullptr; // optional shared waynet/nearby cache across regions of the same World
  SimConfig       config;
  State           s;
  Paths           paths;
  Nearby          nearby;
  PlaceIndex      places;
  SameSecondCache sameSecCache;
  uint64_t        seed = 0;
  size_t          drained = 0;
  explicit Sim(const World& w, SharedCaches* caches = nullptr)
    : world(&w), shared(caches),
      paths(caches ? Paths{} : Paths(w)),
      nearby(caches ? Nearby{} : Nearby(w)) {}

  int64_t                          pathLength(uint32_t from, uint32_t to) { return shared ? shared->length(from,to) : paths.length(from,to); }
  const std::vector<uint32_t>&     pathRoute(uint32_t from, uint32_t to)  { return shared ? shared->route(from,to) : paths.route(from,to); }
  Paths::Sample                    pathSample(uint32_t from, uint32_t to, double f) { return shared ? shared->sample(from,to,f) : paths.sample(from,to,f); }
  const std::vector<Nearby::Item>& nearbyAt(uint32_t g) { return shared ? shared->nearbyAt(g) : nearby.at(g); }
  const Nearby::Index&             nearbyIndexAt(uint32_t g) { return shared ? shared->nearbyIndexAt(g) : nearby.indexAt(g); }
  };

Sim      makeSim(const World& world, const SimConfig& config, SharedCaches* shared = nullptr);
// Back to the export's start (day and minute of `start`): every NPC at start_waypoint doing its entry in force, or its
// start_aistate without a routine; every person's needs at their `start` level with its own noise from `seed`.
void     reset(Sim& sim, uint64_t seed);
void     startEnergy(Sim& sim);
void     updateEnergy(Sim& sim, uint32_t npc);
void     consumeEnergy(Sim& sim, uint32_t npc, Time worked=1, Time span=1, int kcal=0);
// Plays every event up to and including `horizon` and stops there, or earlier at the first second with decisions
// asked: then `out` holds an encoded row per deciding NPC (in NPC order) and the time stays at that second.
// Returns the rows.
size_t   advance(Sim& sim, DecisionBatch& out, Time horizon);
// Same stops and menus as advance, without encoding own/options. The rule-based teacher reads the menu directly.
size_t   advanceToMenu(Sim& sim, DecisionBatch& out, Time horizon);
// Same as advanceToMenu, leaving the built menu in `sim.s.batch` without copying it to an external buffer.
size_t   advanceToMenuInPlace(Sim& sim, Time horizon);
// Ensures `sim.s.queue` has capacity for the deterministic compaction limit (avoids 2x vector growth after copy).
void     reserveQueue(Sim& sim);
// Fills only the feature arrays of a batch built at the current second. Does not change the simulation or its RNG.
void     encode(const Sim& sim, DecisionBatch& batch);
// The choices for the rows of the last batch, one per row in its order. A choice out of its row's mask is a logic
// error (std::logic_error): the policy broke the rules. A place taken by an earlier choice of the same batch is
// `action_failed`, and the NPC keeps what it did.
void     act(Sim& sim, std::span<const Choice> choices);
Snapshot save(const Sim& sim);
void     restore(Sim& sim, const Snapshot& snapshot);
// Durable checkpoint for the same exported world, config and decision mode. Serialize after finishing the frame
// and draining its journal. A failed deserialize leaves the simulation untouched.
std::string serialize(const Sim& sim);
void        deserialize(Sim& sim, std::string_view bytes);
// The journal since the previous call; valid until the next advance, reset or restore.
std::span<const Event> drainEvents(Sim& sim);
// A person's level, own decay and current segment rate of need k at the sim's current time.
double   needLevel(const Sim& sim, uint32_t npc, size_t need);
double   needDecay(const Sim& sim, uint32_t npc, size_t need);
double   needRate(const Sim& sim, uint32_t npc, size_t need);
// A single resident at the simulation clock; coordinates belong to the logical waynet.
Paths::Sample location(Sim& sim, uint32_t npc, uint16_t subsecondMs=0);
inline std::array<float,3> position(Sim& sim, uint32_t npc) { return location(sim,npc).at; }

// Returns a materialized actor back to the logical simulation at its live waynet point (or marks it dead).
// Releases active logical reservations, updates needs to `sim.s.now` and resumes routine/decisions from `point`.
struct ActorSync {
  uint32_t point = NoPoint;
  bool     dead  = false;
  };
void syncActor(Sim& sim, uint32_t npc, const ActorSync& sync);

// Slot helpers covering both native slots [0, world->npcs.size()) and visiting guest slots [world->npcs.size(), slotCount).
inline size_t   slotCount(const Sim& sim) { return sim.s.place.size(); }
inline bool     isGuest(const Sim& sim, uint32_t npc) { return npc>=sim.world->npcs.size(); }
inline bool     isGuestActive(const Sim& sim, uint32_t npc) {
  return npc>=sim.world->npcs.size() && (sim.s.guests[npc-sim.world->npcs.size()].flags & Guest::Active)!=0;
  }
inline uint32_t npcGuild(const Sim& sim, uint32_t npc) {
  return npc<sim.world->npcs.size() ? sim.world->npcs.guild[npc] : sim.s.guests[npc-sim.world->npcs.size()].guild;
  }
inline double   npcWalkSpeed(const Sim& sim, uint32_t npc) {
  return npc<sim.world->npcs.size() ? sim.world->npcs.walkCmPerS[npc] : double(sim.s.guests[npc-sim.world->npcs.size()].walkCmPerS);
  }
inline bool     npcPerson(const Sim& sim, uint32_t npc) {
  return npc<sim.world->npcs.size() ? sim.world->npcs.person[npc]!=0
                                    : (sim.s.guests[npc-sim.world->npcs.size()].flags & Guest::Person)!=0;
  }

// Inter-region travel: direct to a border gate, export from a region, import as a guest, or return to home slot.
void     setTravelGoal(Sim& sim, uint32_t npc, uint32_t goalPoint);
std::string serializeTravelerSocial(const Traveler& traveler);
void deserializeTravelerSocial(Traveler& traveler, std::string_view bytes);
Traveler exportTraveler(Sim& sim, uint32_t npc, uint32_t residentId);
uint32_t importTraveler(Sim& sim, const Traveler& traveler, uint32_t entryPoint, uint32_t goalPoint);
void     returnHome(Sim& sim, uint32_t nativeSlot, const Traveler& traveler, uint32_t entryPoint);

// --- Policies: a batch in, a choice per row out -----------------------------------------------------------------
// The teacher's score of every option of the batch ([n, K], -inf for a closed slot): how much lower the drive
// D = (Σ w·|1 − h|^n)^(1/m) is after the option (the walk, the activity, the walk back to the routine's point —
// Option::back, the rest of the window when longer — then the routine's state) than after the routine over the same
// window — the horizon, but no shorter than the walk and an hour of the activity — minus the walk's cost,
// plus the inertia of the activity in hand (the routine's, scored 0, when it is not a chosen one). In a free entry a
// need forecast to be critical in the next anchor run counts at its forecast low.
void     teacherScores(const Sim& sim, const DecisionBatch& batch, std::span<float> scores);
// The teacher's pick: a weighted draw among the `top` best allowed options, softmax with the temperature (the best
// at 0), on the world's generator.
void     teacher(Sim& sim, const DecisionBatch& batch, std::vector<Choice>& out);
// A uniform draw among the allowed options of each row, on the world's generator: the check of menus and masks.
void     randomPolicy(Sim& sim, const DecisionBatch& batch, std::vector<Choice>& out);
// The drive of levels h (needCount values) by the config's teacher.
double   drive(const World& world, std::span<const double> levels);
// Whether `npc` decides at all: a person with a routine, not protected, of a guild that decides (or an active decider guest).
inline bool decides(const World& world, uint32_t npc) { return !world.npcDecider.empty() && world.npcDecider[npc]!=0; }
inline bool decides(const Sim& sim, uint32_t npc) {
  if(npc<sim.world->npcs.size())
    return decides(*sim.world,npc);
  const uint8_t f = sim.s.guests[npc-sim.world->npcs.size()].flags;
  return (f & (Guest::Active | Guest::Decider))==(Guest::Active | Guest::Decider);
  }
inline bool socialEnabled(const Sim& sim) noexcept { return !sim.s.social.empty(); }

}
