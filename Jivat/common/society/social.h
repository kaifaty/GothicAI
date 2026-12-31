#pragma once

// S6-a social simulation structures and interfaces (reports/society/2026-12-15-social-policy-architecture/README.md).
// Included by society.h; zero engine dependencies (stdlib + fixed-layout value types only).

#include <algorithm>
#include <array>
#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <tuple>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Society {

using Time    = int64_t;
using SimTime = int32_t;
using Seq     = uint32_t;

constexpr uint32_t PlayerId       = 0xFFFFFFFDu; // distinct from NoNpc (0xFFFFFFFF) and AbsentNpc (0xFFFFFFFE)
constexpr uint32_t NoTask         = 0xFFFFFFFFu;
constexpr uint32_t NoPair        = 0xFFFFFFFFu;
constexpr uint32_t NoDutyGroup    = 0xFFFFFFFFu;
constexpr uint32_t NoBeliefBucket = 0xFFFFFFFFu;

constexpr size_t InitRelCap      = 4;
constexpr size_t OrdinaryRelCap  = 16;
constexpr size_t HubRelCap       = 32;
constexpr size_t BeliefCap       = 8;
constexpr size_t TravelerBeliefs = 4;
constexpr size_t MaxGroupChat    = 4;

// Economic / social role inferred from guild, anchor states and config.
enum class SocialRole : uint8_t {
  Citizen   = 0,
  Producer  = 1, // farmer, smith, sawyer, alchemist, cook -> produces goods/food
  Salaried  = 2, // guard, paladin, mage, novice, mercenary -> DutyGroup wage
  Merchant  = 3, // buys goods, sells food (hub: 32 relation slots)
  Innkeeper = 4, // tavern hub: sells meals/drinks & food (hub: 32 relation slots)
  Outlaw    = 5, // bandit / pirate / convict -> off-city income
  };

enum RelationRole : uint8_t {
  RelNone         = 0,
  RelPinned       = 1u << 0, // never evicted
  RelHousehold    = 1u << 1,
  RelGuildPeer    = 1u << 2,
  RelBoss         = 1u << 3,
  RelSubordinate  = 1u << 4,
  RelShiftPartner = 1u << 5,
  RelActiveDebt   = 1u << 6,
  RelMealLoan     = 1u << 7, // due at the next daily settlement
  };

// Compact 12-byte relation slot (sparse pooled per resident; PlayerId uses the same table).
struct RelationSlot {
  uint32_t otherId  = 0xFFFFFFFFu; // global residentId or PlayerId
  uint8_t  fam      = 0;           // familiarity 0..255
  int8_t   aff      = 0;           // affinity -127..+127
  uint8_t  trust    = 128;         // trust 0..255
  uint8_t  roleBits = 0;           // RelationRole bitmask
  int16_t  debt     = 0;           // + other owes me, - I owe other
  uint16_t lastDay  = 0;           // last contact game day (for lazy decay)
  };
static_assert(sizeof(RelationSlot)==12,"RelationSlot must stay 12 bytes");

enum class BeliefKind : uint8_t {
  None          = 0,
  Theft         = 1, // 14-day TTL
  Assault       = 2, // 14-day TTL
  Murder        = 3, // 14-day TTL
  DebtBroken    = 4, // 3-day TTL
  Helped        = 5, // 3-day TTL
  Argue         = 6, // 3-day TTL
  ThreatAtPlace = 7, // 3-day TTL
  Fame          = 8, // 3-day TTL
  Patch         = 9, // 3-day TTL
  // Economic reports use subject for coins and object for a world-local point.
  Price         = 10, // funded harvest bid
  Vacancy       = 11, // offered reward
  Shortage      = 12, // bid at a shop short of food
  Nonpayment    = 13, // missing wages or task reward
  };

enum class BeliefSource : uint8_t {
  Saw        = 0,
  Heard      = 1,
  Inferred   = 2,
  PlayerTold = 3,
  };

enum BeliefFlag : uint8_t {
  BeliefToldMask   = 0x03u, // 2 bits: toldCount 0..3
  BeliefSilenced   = 1u << 2,
  BeliefIsLie      = 1u << 3, // truth flag hidden from SocPolicy
  BeliefTaskPinned = 1u << 4, // pinned by an active DeliverNews task (never evicted)
  };

// Compact 16-byte belief slot (up to 8 per resident in lazy buckets).
struct BeliefSlot {
  uint32_t subject  = 0xFFFFFFFFu; // residentId or PlayerId
  uint32_t object   = 0xFFFFFFFFu; // second participant or waypointId
  uint32_t timeMin  = 0;           // game minutes since day 0 00:00
  uint8_t  kind     = 0;           // BeliefKind
  uint8_t  source   = 0;           // BeliefSource
  uint8_t  strength = 0;           // 0..255 (decays across hops)
  uint8_t  flags    = 0;           // BeliefFlag
  };
static_assert(sizeof(BeliefSlot)==16,"BeliefSlot must stay 16 bytes");

inline uint8_t beliefToldCount(const BeliefSlot& b) noexcept { return uint8_t(b.flags & BeliefToldMask); }
inline bool    beliefIsMajor(BeliefKind k) noexcept {
  return k==BeliefKind::Theft || k==BeliefKind::Assault || k==BeliefKind::Murder;
  }

enum class TaskKind : uint8_t {
  DeliverNews = 0,
  FetchFood   = 1,
  CoverShift  = 2,
  SettleDebt  = 3,
  Directive   = 4, // player / LLM / director patch task
  };

enum class TaskStatus : uint8_t {
  Open      = 0,
  Active    = 1,
  Done      = 2,
  Failed    = 3,
  Cancelled = 4,
  };

// Global active task pool record (exact 32 bytes).
struct Task {
  uint32_t id        = NoTask;
  uint32_t parentId  = NoTask;      // chain link: Hero -> Diego -> Lester
  uint32_t giver     = 0xFFFFFFFFu; // residentId or PlayerId
  uint32_t executor  = 0xFFFFFFFFu; // residentId or NoNpc
  uint32_t targetNpc = 0xFFFFFFFFu; // residentId, PlayerId, or NoNpc
  uint32_t targetObj = 0xFFFFFFFFu; // waypoint or belief index
  SimTime  deadline  = 0;           // game seconds
  uint16_t reward    = 0;           // gold reward
  uint8_t  kind      = 0;           // TaskKind
  uint8_t  status    = 0;           // TaskStatus
  };
static_assert(sizeof(Task)==32,"Task must stay 32 bytes");

enum class DutyRole : uint8_t {
  Guard     = 0,
  Mage      = 1,
  Mercenary = 2,
  Merchant  = 3,
  Innkeeper = 4,
  Craftsman = 5,
  Laborer   = 6,
  Custom    = 7,
  };

// Universal profession shift/duty group (reusable across guards, mages, mercenaries, merchants, other worlds).
struct DutyGroup {
  uint8_t  roleKind       = uint8_t(DutyRole::Guard);
  uint8_t  minActive      = 1;
  uint8_t  shiftHours     = 8;
  uint8_t  handoffBeliefs = 1;
  uint16_t payPerShift    = 25;
  uint8_t  postCount      = 0;
  uint8_t  memberCount    = 0;
  uint32_t workPoints[4]  = {0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu};
  uint32_t members[8]     = {0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu,
                             0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu};
  };

// Trade terms in Option::payloadSlot, retained in the chosen activity during travel.
enum TradeTerms : uint8_t {
  ToolLot = 1, Hauled = 2, Consign = 4, Reclaim = 8, BuyConsigned = 16,
  // TradeSellGoods offers carry the agreed wage in the payload through travel.
  DeliverJob = 9, HireBase = 10, HireMax = 26,
  PeerBid = 32, PeerDiscount = 33, PeerCounter = 64, PeerBarter = 128
  };

struct Consignment {
  uint32_t owner = 0;
  int32_t price = 0;
  Time expires = 0;
  };

// Finite social action types carried by Option when Option::type == OptionType::Social.
enum class SocialAction : uint8_t {
  None             = 0,
  Chat             = 1,  // bilateral paired conversation
  JoinChat         = 2,  // join existing tavern/campfire group (up to 4)
  Gossip           = 3,  // pass a fresh BeliefSlot to targetNpc
  TradeBuyMeal     = 4,  // buy meal/drink at open innkeeper/merchant
  TradeBuyFood     = 5,  // buy food_stock from open merchant
  TradeSellGoods   = 6,  // sell goods_stock to open merchant
  HelpShareFood    = 7,  // share food_stock with hungry acquaintance
  HelpGiveCoin     = 8,  // lend/give gold to broke acquaintance
  TaskWork         = 9,  // execute active Task
  TaskDelegate     = 10, // delegate active Task to trusted acquaintance
  ConflictArgue    = 11, // verbal argument (mood/aff drop)
  ConflictAccuse   = 12, // accuse suspected/known culprit
  ConflictAmends   = 13, // repay debt / reconcile
  SafetyShelter    = 14, // retreat home / safe indoor point
  SafetyAlertGuard = 15, // report Theft/Assault/Threat belief to guard
  SafetyIntervene  = 16, // brave/guard response to nearby threat
  ShiftHandoff     = 17, // relieve DutyGroup partner + transfer shift beliefs
  Steal            = 18, // personality-gated theft (honesty <= 2)
  RespondAccept    = 19, // 2-option Respond menu: accept incoming proposal
  RespondDecline   = 20, // 2-option Respond menu: decline incoming proposal
  };

enum class PairedPhase : uint8_t {
  None            = 0,
  Approaching     = 1,
  WaitingResponse = 2,
  Active          = 3,
  };

// Active bilateral or group (up to 4) social session.
struct PairedSession {
  uint32_t     id             = NoPair;
  SocialAction action         = SocialAction::None;
  PairedPhase  phase          = PairedPhase::None;
  uint8_t      count          = 0;
  uint32_t     initiator      = 0xFFFFFFFFu;
  uint32_t     participants[MaxGroupChat] = {0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu};
  uint32_t     point          = 0xFFFFFFFFu;
  SimTime      begin          = -1;
  SimTime      deadline       = 0;
  uint32_t     taskId         = NoTask;
  uint8_t      payloadSlot    = 0;
  int16_t      goldAmount     = 0;
  int8_t       foodAmount     = 0;
  };

// Incoming bilateral proposal waiting for target's 2-option [Accept, Decline] SocPolicy response.
struct SocialProposal {
  bool operator==(const SocialProposal&) const = default;
  uint32_t     pairId      = NoPair;
  uint32_t     fromNpc     = 0xFFFFFFFFu;
  SocialAction action      = SocialAction::None;
  uint32_t     point       = 0xFFFFFFFFu;
  uint32_t     taskId      = NoTask;
  SimTime      expiresAt   = 0;
  uint8_t      payloadSlot = 0;
  int16_t      goldAmount  = 0;
  int8_t       foodAmount  = 0;
  };

// Validated external patch interface (Player / Gemma / Sol / Director -> society-core).
enum class PatchKind : uint8_t {
  CreateTask       = 0,
  TransferResource = 1,
  AdjustRelation   = 2,
  InjectBelief     = 3,
  OverrideActivity = 4,
  };

enum class PatchRejectReason : uint8_t {
  Ok                   = 0,
  Disabled             = 1,
  StaleSeq             = 2,
  InvalidNpc           = 3,
  InsufficientResource = 4,
  Forbidden            = 5,
  InvalidArgs          = 6,
  };

struct Patch {
  PatchKind  kind        = PatchKind::CreateTask;
  uint64_t   expectedSeq = 0;           // 0 = skip revision check; otherwise must match socialRevision(sim)
  uint32_t   npc         = 0xFFFFFFFFu; // primary actor (executor / giver / receiver)
  uint32_t   otherNpc    = 0xFFFFFFFFu; // secondary actor or PlayerId
  uint32_t   point       = 0xFFFFFFFFu; // waypoint or target object
  uint32_t   parentTask  = NoTask;      // for CreateTask chaining
  int32_t    goldDelta   = 0;
  int32_t    foodDelta   = 0;
  int16_t    dAff        = 0;
  int16_t    dTrust      = 0;
  int16_t    dDebt       = 0;
  uint16_t   minutes     = 30;
  uint16_t   state       = 0xFFFFu;
  uint8_t    subKind     = 0;           // TaskKind or BeliefKind
  uint8_t    source      = 0;           // BeliefSource
  uint8_t    strength    = 200;
  uint8_t    flags       = 0;           // BeliefFlag (e.g. BeliefIsLie)
  };

struct PatchResult {
  PatchRejectReason status    = PatchRejectReason::Ok;
  uint32_t          createdId = NoTask; // created Task id for CreateTask
  };

enum DutyFlag : uint8_t {
  DutyNone       = 0,
  DutyOnShift    = 1u << 0,
  DutyIsHub      = 1u << 1,
  DutyWorking    = 1u << 2,
  DutyPaidMeal   = 1u << 3, // already charged for this segment on arrival
  DutyHandoffDue = 1u << 4,
  DutyResigned   = 1u << 5,
  };

// Configuration block parsed from optional `"social"` JSON section in config.json.
struct SocialConfig {
  std::unordered_map<uint32_t,SocialRole> guildRoles;
  std::unordered_map<uint32_t,DutyRole> dutyRoles;
  std::vector<std::string> merchantIds, innkeeperIds, productionStates, foodStates;
  std::string talkState, mealState, offDutyState;
  bool    enabled          = false;
  bool    strictEconomy    = false;   // finite treasury, funded trade and no automatic restocking
  std::unordered_map<std::string,uint8_t> farmingSkill, tradeSkill, localKnowledge;
  bool    marketExchange = true, harvestContracts = true;
  int32_t foodLifetime = 0; // seconds, zero keeps daily losses
  bool    supplyOrders = false, foodReserve = false;
  bool    households       = false;
  bool    privateHiring    = false;   // strict harvest contracts and career changes
  bool    economicMemory   = false;    // strict local observations and planning
  bool    directTrade      = true;    // local cash and barter, strict economy only
  bool    consignment      = true;    // one unpaid harvest lot per shop in strict mode
  bool    uniformStart     = false;   // identical initial resources regardless of occupation
  bool    equalSimulation  = true;    // simulate ALL human NPCs equally (no static plot ban)
  bool    pairedSocialOnly = true;    // mask empty-point standalone smalltalk in favor of paired Chat
  int32_t startGold        = 30;
  uint8_t startFood        = 2;
  uint8_t forageCapacity   = 2;     // portions per gathering point
  Time    forageRegenSec   = 12 * 3600; // interval per portion
  int32_t baseMealPrice    = 6;
  int32_t baseFoodPrice    = 8;
  int32_t baseGoodsPrice   = 16;
  int32_t defaultShiftPay  = 25;
  int32_t outlawDailyPay   = 18;
  uint8_t shiftHours       = 8;
  int64_t chatRangeSec     = 15 * 60; // max walk for casual chat
  int64_t gossipRangeSec   = 30 * 60; // max walk for acquaintance gossip/help/conflict
  int64_t taskRangeSec     = 60 * 60; // max walk for tasks
  int64_t pairCooldownSec  = 90 * 60; // per-pair cooldown after chat/decline
  int64_t stealCooldownSec = 36 * 3600;
  int32_t gossipTtlDays    = 3;
  int32_t majorTtlDays     = 14;
  int8_t  merchantRefuseAff = -50;    // hard mask: merchants refuse customers with aff <= -50
  int32_t merchantTargetFood = 24;    // soft restock target per merchant/innkeeper
  };

// Optional per-resident totals for the single-world summary runner. Kept outside
// State so the journal, checkpoint layout and normal player costs stay unchanged.
struct SocialFlows {
  int64_t portAdvanced=0, portReturned=0, portOffset=0, portLoss=0;
  int64_t exportLots=0, exportRevenue=0, portLots=0; // Port lots come from shelves, other exports from cargo.
  int64_t homeSpoiled=0, agedUnits=0, overflowUnits=0, closedUnits=0, convertedLots=0;
  int64_t lostRawNoAttempt=0, lostRawCapacity=0, lostRawPrice=0, lostRawOther=0;
  int64_t firstTradeAt=0, firstHireAt=0, firstReserveAt=0;
  int64_t orderPosted=0, orderFilled=0, orderExpired=0, orderCancelled=0;
  int64_t orderLocked=0, orderRefund=0, orderPaid=0, orderUnfunded=0;
  int64_t orderNoRoute=0, orderIdle=0, orderPartial=0;
  int64_t reserveIn=0, reserveOut=0, reserveLost=0, reserveStolen=0;
  int64_t shortageAt=0, detectedAt=0, deliveredAt=0, restoredAt=0;
  int64_t postedAt=0, departedAt=0; // latest attempt
  int64_t paidOrderAt=0, paidHireAt=0, paidWalkAt=0, paidRecoveryAt=0; // first payment
  int64_t homeFoodIn=0, homeFoodOut=0, homeGoldIn=0, homeGoldOut=0;
  int64_t homeJoined=0, homeLeft=0, homeWork=0;
  int64_t soloWork=0, splitFood=0, splitGold=0; // Splits are included in homeFoodIn/homeGoldIn.
  int64_t jobOffers=0, jobStarted=0, jobDone=0, fieldLots=0, jobLapsed=0, jobRejected=0;
  int64_t jobCoinIn=0, jobCoinOut=0, jobFoodIn=0, jobFoodOut=0, learned=0, openedShop=0, leftService=0;
  int64_t shiftPay=0, shiftMiss=0, workPay=0, workMiss=0;
  int64_t shiftPaidCount=0, shiftMissCount=0, workPaidCount=0, workMissCount=0;
  int64_t rewardIn=0, rewardOut=0, publicReward=0, rewardDeferred=0, salesTax=0, tax=0, subsidy=0;
  int64_t shopRevenue=0, foodCost=0, goodsRevenue=0, goodsCost=0, clearing=0;
  int64_t lateLoans=0;
  int64_t demandRows=0, bulkFilled=0, peerOffers=0, counterOffers=0, peerRefused=0;
  int64_t peerSold=0, peerBought=0, peerRevenue=0, peerCost=0, barterIn=0, barterOut=0;
  int64_t deposited=0, returned=0, cancelled=0, consignedSales=0, lotSpoiled=0, commission=0;
  int64_t helpGoldIn=0, helpGoldOut=0, theftGoldIn=0, theftGoldOut=0, debtIn=0, debtOut=0;
  int64_t foodMade=0, foodBought=0, foodEaten=0, foodSpoiled=0, foodSubsidy=0;
  int64_t helpFoodIn=0, helpFoodOut=0, theftFoodIn=0, theftFoodOut=0;
  int64_t harvested=0, cargoSpoiled=0, cargoSold=0, toolsReceived=0, freight=0, deliverySec=0;
  int64_t supplyFull=0, supplySlow=0, routeMissing=0, routeFar=0, widerOffers=0, deliveryRejected=0;
  int64_t goodsMade=0, goodsSold=0, goodsWorn=0, goodsReceived=0;
  int64_t cooked=0;
  int64_t forageTaken=0, forageEaten=0, foragePartialSec=0, forageEmpty=0, forageSkipped=0;
  int64_t ownLots=0, shopRestock=0, shopSpoiled=0, shopMeals=0, shopBulk=0, mealsBought=0, forageStarts=0;

  // Menu candidates and options are distinct from failed settlements on arrival.
  int64_t saleRows=0, noShopRows=0, saleOffers=0;
  int64_t maskClosed=0, maskHostile=0, maskTravel=0, maskStock=0, maskReserve=0, maskPoor=0, maskBrokeShop=0, maskFullShop=0;
  int64_t failUnavailable=0, failCash=0, failStock=0, failCapacity=0;

  int64_t goldDelta() const {
    return portAdvanced-portReturned-portOffset+orderRefund-orderLocked+orderPaid+homeGoldIn-homeGoldOut+jobCoinIn-jobCoinOut+peerRevenue-peerCost+shiftPay+workPay+rewardIn+publicReward-rewardOut-tax+subsidy+shopRevenue-foodCost+
           goodsRevenue-goodsCost+helpGoldIn-helpGoldOut+theftGoldIn-theftGoldOut+debtIn-debtOut;
    }
  int64_t foodDelta() const {
    return 2*cooked+homeFoodIn-homeFoodOut+jobFoodIn-jobFoodOut+foodMade+foodBought-foodEaten-foodSpoiled+foodSubsidy+helpFoodIn-helpFoodOut+theftFoodIn-theftFoodOut;
    }
  int64_t goodsDelta() const { return goodsMade-cooked-ownLots+toolsReceived+barterIn-barterOut-goodsSold+portLots-goodsWorn-cargoSpoiled-peerSold-deposited+returned; }
  int64_t shopDelta() const { return reserveOut-reserveIn+2*(goodsReceived-toolsReceived+ownLots)+shopRestock-shopSpoiled-shopMeals-shopBulk-2*portLots; }
  int64_t treasuryDelta(bool strict) const { return tax-shiftPay-clearing-(strict ? workPay+publicReward : 0); }
  };

// Runtime summary counters for fast 7d/30d reporting and contracts.
struct SocialStats {
  uint64_t pairedChats      = 0;
  uint64_t groupJoins       = 0;
  uint64_t proposalsAccepted = 0;
  uint64_t proposalsDeclined = 0;
  uint64_t gossipsPassed    = 0;
  uint64_t tradesMeal       = 0;
  uint64_t tradesFood       = 0;
  uint64_t tradesGoods      = 0;
  uint64_t helpsGiven       = 0;
  uint64_t tasksCreated     = 0;
  uint64_t tasksCompleted   = 0;
  uint64_t tasksFailed      = 0;
  uint64_t tasksDelegated   = 0;
  uint64_t conflicts        = 0;
  uint64_t amends           = 0;
  uint64_t alerts           = 0;
  uint64_t shiftHandoffs    = 0;
  uint64_t shiftsPaid       = 0;
  uint64_t stealsAttempted  = 0;
  uint64_t stealsCaught     = 0;
  uint64_t patchesApplied   = 0;
  uint64_t patchesRejected  = 0;
  };

struct BeliefBucket {
  std::array<BeliefSlot,BeliefCap> slots{};
  uint8_t                          count = 0;
  };

// Compact social state stored inside Society::State (empty / 0 bytes when social.enabled == false).
struct Career {
  uint8_t experience = 0, missed = 0;
  uint16_t practice = 0; // Paid field seconds toward the next hour.
  };

struct SupplyOrder {
  Time deadline = 0;
  int32_t wage = 0;
  uint8_t remaining = 0, reserve = 0;
  };

struct FieldProgress {
  uint32_t point;
  SimTime  day;
  uint16_t seconds;
  };

constexpr Time JobTerm = 8*3600;

struct PrivateJob {
  uint32_t employer = 0;
  int32_t wage = 0; // zero denotes one personal ration
  Time deadline = 0;
  uint8_t harvested = 0;
  uint16_t worked = 0;
  Time creditedUntil = 0;
  uint16_t reservedPortions = 2;
  uint16_t lots = 0; // Employer output pending shift settlement, never delivery cargo.
  };

struct Home {
  bool operator==(const Home&) const = default;
  uint32_t partner = 0xFFFFFFFFu;
  uint8_t food = 0;
  int32_t gold = 0;
  };

enum class FoodStore : uint8_t { Personal, Cargo, Shelf, Home, Reserve, Consigned };

struct FoodUnit {
  Time born = 0;
  uint8_t attempts = 0; // attempted, capacity refused, quote unaffordable
  uint16_t kcal = 0; // Product trial only. Zero uses the ordinary portion.
  uint32_t payee = 0xFFFFFFFFu; // Stand-only provenance, never used for decisions or checkpoints.
  };

// Dense packed flat hash map with power-of-2 bucket table and Knuth Algorithm R backward-shift deletion.
// Zero heap allocations when empty; swap-remove on erase preserves O(N) packed iteration.
template<class K, class V>
struct FlatMap {
  struct Entry {
    K first;
    V second;
    bool operator==(const Entry&) const = default;
    };

  using key_type        = K;
  using mapped_type     = V;
  using value_type      = Entry;
  using size_type       = size_t;
  using difference_type = ptrdiff_t;

  struct const_iterator;
  struct iterator {
    using iterator_category = std::random_access_iterator_tag;
    using value_type        = Entry;
    using difference_type   = ptrdiff_t;
    using pointer           = Entry*;
    using reference         = Entry&;

    iterator() = default;
    reference operator*() const noexcept { return *ptr; }
    pointer   operator->() const noexcept { return ptr; }
    reference operator[](difference_type n) const noexcept { return ptr[n]; }
    iterator& operator++() noexcept { ++ptr; return *this; }
    iterator  operator++(int) noexcept { iterator tmp = *this; ++ptr; return tmp; }
    iterator& operator--() noexcept { --ptr; return *this; }
    iterator  operator--(int) noexcept { iterator tmp = *this; --ptr; return tmp; }
    iterator& operator+=(difference_type n) noexcept { ptr += n; return *this; }
    iterator& operator-=(difference_type n) noexcept { ptr -= n; return *this; }
    iterator  operator+(difference_type n) const noexcept { return iterator(ptr + n); }
    iterator  operator-(difference_type n) const noexcept { return iterator(ptr - n); }
    friend iterator operator+(difference_type n, const iterator& it) noexcept { return iterator(it.ptr + n); }
    difference_type operator-(const iterator& o) const noexcept { return ptr - o.ptr; }
    bool operator==(const iterator& o) const noexcept = default;
    auto operator<=>(const iterator& o) const noexcept = default;
  private:
    friend struct FlatMap;
    friend struct const_iterator;
    explicit iterator(Entry* p) noexcept : ptr(p) {}
    Entry* ptr = nullptr;
    };

  struct const_iterator {
    using iterator_category = std::random_access_iterator_tag;
    using value_type        = Entry;
    using difference_type   = ptrdiff_t;
    using pointer           = const Entry*;
    using reference         = const Entry&;

    const_iterator() = default;
    const_iterator(const iterator& it) noexcept : ptr(it.ptr) {}
    reference operator*() const noexcept { return *ptr; }
    pointer   operator->() const noexcept { return ptr; }
    reference operator[](difference_type n) const noexcept { return ptr[n]; }
    const_iterator& operator++() noexcept { ++ptr; return *this; }
    const_iterator  operator++(int) noexcept { const_iterator tmp = *this; ++ptr; return tmp; }
    const_iterator& operator--() noexcept { --ptr; return *this; }
    const_iterator  operator--(int) noexcept { const_iterator tmp = *this; --ptr; return tmp; }
    const_iterator& operator+=(difference_type n) noexcept { ptr += n; return *this; }
    const_iterator& operator-=(difference_type n) noexcept { ptr -= n; return *this; }
    const_iterator  operator+(difference_type n) const noexcept { return const_iterator(ptr + n); }
    const_iterator  operator-(difference_type n) const noexcept { return const_iterator(ptr - n); }
    friend const_iterator operator+(difference_type n, const const_iterator& it) noexcept { return const_iterator(it.ptr + n); }
    friend difference_type operator-(const const_iterator& a, const const_iterator& b) noexcept { return a.ptr - b.ptr; }
    friend bool operator==(const const_iterator& a, const const_iterator& b) noexcept { return a.ptr == b.ptr; }
    friend auto operator<=>(const const_iterator& a, const const_iterator& b) noexcept { return a.ptr <=> b.ptr; }
  private:
    friend struct FlatMap;
    explicit const_iterator(const Entry* p) noexcept : ptr(p) {}
    const Entry* ptr = nullptr;
    };

  static constexpr uint32_t EmptySlot  = 0xFFFFFFFFu;
  static constexpr uint32_t MinBuckets = 16u;

  std::vector<Entry>    entries;
  std::vector<uint32_t> buckets;

  bool   empty() const noexcept { return entries.empty(); }
  size_t size() const noexcept { return entries.size(); }

  iterator       begin() noexcept { return iterator(entries.data()); }
  iterator       end() noexcept { return iterator(entries.data() + entries.size()); }
  const_iterator begin() const noexcept { return const_iterator(entries.data()); }
  const_iterator end() const noexcept { return const_iterator(entries.data() + entries.size()); }
  const_iterator cbegin() const noexcept { return begin(); }
  const_iterator cend() const noexcept { return end(); }

  void clear() noexcept {
    entries.clear();
    buckets.clear();
    }

  void reserve(size_t n) {
    if(n==0)
      return;
    constexpr size_t maxPow2 = size_t(1) << (sizeof(size_t) * 8u - 1u);
    const size_t need = n >= maxPow2 / 2u ? maxPow2 : std::bit_ceil(std::max<size_t>(MinBuckets, n * 2u));
    if(need > buckets.size())
      rehash(need);
    entries.reserve(n);
    }

  iterator find(const K& key) {
    if(entries.empty())
      return end();
    const uint32_t slot = probeBucket(key);
    return buckets[slot]==EmptySlot ? end() : iterator(entries.data() + buckets[slot]);
    }

  const_iterator find(const K& key) const {
    if(entries.empty())
      return end();
    const uint32_t slot = probeBucket(key);
    return buckets[slot]==EmptySlot ? end() : const_iterator(entries.data() + buckets[slot]);
    }

  bool   contains(const K& key) const { return find(key)!=end(); }
  size_t count(const K& key) const { return contains(key) ? size_t(1) : size_t(0); }

  V& at(const K& key) {
    auto it = find(key);
    if(it==end())
      throw std::out_of_range("FlatMap::at");
    return it->second;
    }

  const V& at(const K& key) const {
    auto it = find(key);
    if(it==end())
      throw std::out_of_range("FlatMap::at");
    return it->second;
    }

  template<class... Args>
  std::pair<iterator,bool> try_emplace(const K& key, Args&&... args) {
    uint32_t slot = 0;
    if(!buckets.empty()) {
      slot = probeBucket(key);
      if(buckets[slot]!=EmptySlot)
        return {iterator(entries.data() + buckets[slot]), false};
      }
    if(buckets.empty() || (entries.size() + 1u) * 2u > buckets.size()) {
      rehash(buckets.empty() ? size_t(MinBuckets) : buckets.size() * 2u);
      slot = probeBucket(key);
      }
    const uint32_t newIdx = uint32_t(entries.size());
    entries.push_back(Entry{key, V(std::forward<Args>(args)...)});
    buckets[slot] = newIdx;
    return {iterator(entries.data() + newIdx), true};
    }

  template<class... Args>
  std::pair<iterator,bool> emplace(const K& key, Args&&... args) {
    return try_emplace(key, std::forward<Args>(args)...);
    }

  std::pair<iterator,bool> emplace(const Entry& e) {
    return try_emplace(e.first, e.second);
    }

  std::pair<iterator,bool> emplace(Entry&& e) {
    return try_emplace(e.first, std::move(e.second));
    }

  V& operator[](const K& key) {
    return try_emplace(key).first->second;
    }

  size_t erase(const K& key) {
    if(entries.empty())
      return 0;
    const uint32_t slot = probeBucket(key);
    if(buckets[slot]==EmptySlot)
      return 0;
    eraseAtIndex(buckets[slot], slot);
    return 1;
    }

  iterator erase(const_iterator pos) {
    if(entries.empty() || pos.ptr==nullptr)
      return end();
    const ptrdiff_t diff = pos.ptr - entries.data();
    if(diff < 0 || size_t(diff) >= entries.size())
      return end();
    const uint32_t idx = uint32_t(diff);
    const uint32_t slot = probeBucket(entries[idx].first);
    eraseAtIndex(idx, slot);
    return iterator(entries.data() + idx);
    }

  bool operator==(const FlatMap& other) const {
    if(entries.size()!=other.entries.size())
      return false;
    for(const auto& e : entries) {
      const auto it = other.find(e.first);
      if(it==other.end() || !(it->second==e.second))
        return false;
      }
    return true;
    }

private:
  static uint64_t hashKey(const K& key) noexcept {
    uint64_t x = uint64_t(key);
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
    }

  uint32_t probeBucket(const K& key) const {
    const uint32_t mask = uint32_t(buckets.size() - 1u);
    uint32_t slot = uint32_t(hashKey(key)) & mask;
    while(true) {
      const uint32_t idx = buckets[slot];
      if(idx==EmptySlot || entries[idx].first==key)
        return slot;
      slot = (slot + 1u) & mask;
      }
    }

  void rehash(size_t newCap) {
    size_t cap = MinBuckets;
    while(cap < newCap)
      cap <<= 1u;
    buckets.assign(cap, EmptySlot);
    const uint32_t mask = uint32_t(cap - 1u);
    for(size_t i = 0; i < entries.size(); ++i) {
      uint32_t slot = uint32_t(hashKey(entries[i].first)) & mask;
      while(buckets[slot]!=EmptySlot)
        slot = (slot + 1u) & mask;
      buckets[slot] = uint32_t(i);
      }
    }

  void eraseAtIndex(uint32_t deadIdx, uint32_t bucketSlot) {
    const uint32_t mask = uint32_t(buckets.size() - 1u);
    uint32_t hole = bucketSlot;
    uint32_t scan = (hole + 1u) & mask;
    while(buckets[scan]!=EmptySlot) {
      const uint32_t candIdx = buckets[scan];
      const uint32_t ideal = uint32_t(hashKey(entries[candIdx].first)) & mask;
      if(((hole - ideal) & mask) < ((scan - ideal) & mask)) {
        buckets[hole] = candIdx;
        hole = scan;
        }
      scan = (scan + 1u) & mask;
      }
    buckets[hole] = EmptySlot;

    const uint32_t lastIdx = uint32_t(entries.size() - 1u);
    if(deadIdx != lastIdx) {
      const uint32_t movedSlot = probeBucket(entries[lastIdx].first);
      buckets[movedSlot] = deadIdx;
      entries[deadIdx] = std::move(entries[lastIdx]);
      }
    entries.pop_back();
    if(entries.empty())
      buckets.clear();
    }
  };

struct SocialState {
  std::map<std::pair<FoodStore,uint32_t>,std::vector<FoodUnit>> foodDates;
  std::set<std::tuple<Time,FoodStore,uint32_t>> foodExpiry;
  // The lower native slot holds the pair's only balance.
  std::vector<Home> homes;
  const Home* pool(uint32_t npc) const {
    if(npc>=homes.size() || homes[npc].partner>=homes.size())
      return nullptr;
    return &homes[npc<homes[npc].partner ? npc : homes[npc].partner];
    }
  bool hasRation(uint32_t npc) const {
    const auto* home = pool(npc);
    return foodStock[npc]>0 || (home && home->food>0);
    }
  int64_t mealFunds(uint32_t npc) const {
    const auto* home = pool(npc);
    return int64_t(gold[npc])+(home ? home->gold : 0);
    }
  std::vector<Career> careers;
  std::map<uint32_t,SupplyOrder> supply; // shop -> reserved wages and emergency food
  std::map<uint32_t,PrivateJob> privateJobs; // worker slot -> accepted harvest order
  std::map<uint32_t,FieldProgress> fieldProgress; // one unfinished personal lot per worker
  std::unordered_map<uint32_t,uint32_t> fieldTargets; // current activity target, rebuilt on load
  std::map<uint32_t,uint32_t> hiredWorker; // employer -> worker, rebuilt on load
  // --- Hot SoA arrays (19 bytes/resident -> total hot State ~172 B <= 200 B) ---
  std::vector<int32_t>                gold;        // 4 B
  std::vector<uint8_t>                foodStock;   // 1 B
  std::vector<uint8_t>                goodsStock;  // 1 B
  std::vector<uint8_t>                foodCargo;   // harvest lots included in goodsStock
  std::vector<int16_t>                mood;        // 2 B (-10000..+10000)
  std::vector<uint16_t>               safety;      // 2 B (0..10000, 10000 = safe)
  std::vector<std::array<uint8_t,3>>  lastActions; // 3 B
  std::vector<uint8_t>                dutyFlags;   // 1 B (DutyFlag)
  std::vector<uint32_t>               activeTask;  // 4 B (NoTask or index in tasks)
  std::vector<uint8_t>                socialRole;  // 1 B (SocialRole)

  // --- Scheduling & duty bookkeeping (cold, touched only on social/shift events) ---
  std::vector<Seq>                    socialSeq;   // Pending::Social guard per NPC
  std::vector<uint32_t>               pairOf;      // active PairedSession index or NoPair
  std::vector<uint32_t>               dutyGroupOf; // DutyGroup index or NoDutyGroup
  std::vector<uint8_t>                dutyPhase;   // staggered shift phase 0..2
  std::vector<uint32_t>               dutyWorkSec; // seconds worked in current shift
  std::vector<SimTime>                dutyLastTick;// last timestamp accounted into dutyWorkSec
  std::vector<SimTime>                workLastTick;// last timestamp accounted for goods production

  // --- Sparse / pooled social memory ---
  std::vector<uint32_t>               relOffset;   // start offset in relPool per NPC
  std::vector<uint8_t>                relCount;    // live relations count
  std::vector<uint8_t>                relCap;      // current bucket capacity: 0, 4, 8, 16, or 32
  std::vector<RelationSlot>           relPool;     // contiguous flat relation storage
  std::array<std::vector<uint32_t>,4> relFree;     // free relOffset blocks for cap {4, 8, 16, 32}; empty when idle
  std::vector<uint32_t>               beliefBucket;// index in beliefBuckets or NoBeliefBucket
  std::vector<BeliefBucket>           beliefBuckets;
  std::vector<Task>                   tasks;
  std::vector<uint32_t>               unpaidTasks; // completed tasks awaiting a resident or funds
  std::vector<PairedSession>          pairs;
  std::vector<uint32_t>               freePairs;
  FlatMap<uint32_t,SocialProposal>    proposals;     // targetNpc -> incoming proposal
  FlatMap<uint32_t,uint64_t>          pendingTarget; // npc -> (resId<<32)|targetSlot (or (taskId<<32)|taskId for TaskWork)
  FlatMap<uint32_t,uint64_t>          guestOriginTask; // guestSlot -> (srcTaskId<<32)|localTaskId
  FlatMap<uint64_t,SimTime>           pairCooldowns; // (min<<32)|max -> expiry
  FlatMap<uint32_t,SimTime>           stealCooldown; // npc -> expiry
  std::map<uint32_t,Consignment>              consignments; // shop slot -> one harvest lot
  FlatMap<uint32_t,uint32_t>                  consignmentByOwner; // owner npc -> shop slot
  std::vector<Time>                           forageReady; // when each point will next be full
  FlatMap<uint32_t,int32_t>           merchantFood;  // merchant npc -> stock

  void setConsignment(uint32_t shop, const Consignment& lot) {
    const auto prev = consignments.find(shop);
    if(prev!=consignments.end() && prev->second.owner!=lot.owner) {
      const auto ownIt = consignmentByOwner.find(prev->second.owner);
      if(ownIt!=consignmentByOwner.end() && ownIt->second==shop)
        consignmentByOwner.erase(ownIt);
      }
    consignments[shop] = lot;
    consignmentByOwner[lot.owner] = shop;
    }
  std::map<uint32_t,Consignment>::iterator eraseConsignment(std::map<uint32_t,Consignment>::iterator it) {
    const auto ownIt = consignmentByOwner.find(it->second.owner);
    if(ownIt!=consignmentByOwner.end() && ownIt->second==it->first)
      consignmentByOwner.erase(ownIt);
    return consignments.erase(it);
    }
  void eraseConsignmentAtShop(uint32_t shop) {
    const auto it = consignments.find(shop);
    if(it!=consignments.end())
      eraseConsignment(it);
    }
  bool hasConsignmentOwner(uint32_t owner) const noexcept {
    return consignmentByOwner.contains(owner);
    }
  std::vector<DutyGroup>              dutyGroups;
  static constexpr int64_t            OpeningTreasury = 10000;
  int64_t                             treasuryGold = OpeningTreasury;
  SimTime                             nextDailyAt  = 0;
  SocialStats                         stats;

  // --- Spatial occupancy index by graph point (flat intrusive doubly-linked list: 0 inner heap allocs on Sim copy) ---
  std::vector<uint32_t>               atPointHead;   // point -> first resident or NoNpc
  std::vector<uint32_t>               atPointTail;   // point -> last resident or NoNpc
  std::vector<uint32_t>               atPointCount;  // point -> occupant count
  std::vector<uint32_t>               atPointPrev;   // resident -> prev resident in bucket or NoNpc
  std::vector<uint32_t>               atPointNext;   // resident -> next resident in bucket or NoNpc
  std::vector<uint32_t>               atPointBucket; // resident -> graph point g or NoPoint

  uint32_t pointCount(uint32_t g) const noexcept {
    return g<atPointCount.size() ? atPointCount[g] : 0u;
    }
  bool isAtPoint(uint32_t npc, uint32_t g) const noexcept {
    return npc<atPointBucket.size() && atPointBucket[npc]==g;
    }
  template<class Fn>
  void forEachAtPoint(uint32_t g, Fn&& fn) const {
    if(g>=atPointHead.size())
      return;
    for(uint32_t p=atPointHead[g]; p!=0xFFFFFFFFu; p=atPointNext[p])
      if(!fn(p))
        break;
    }
  std::vector<uint32_t> pointOccupants(uint32_t g) const {
    std::vector<uint32_t> out;
    if(g>=atPointCount.size() || atPointCount[g]==0)
      return out;
    out.reserve(atPointCount[g]);
    for(uint32_t p=atPointHead[g]; p!=0xFFFFFFFFu; p=atPointNext[p])
      out.push_back(p);
    return out;
    }

  bool empty() const noexcept { return gold.empty(); }
  void clear() { *this = SocialState{}; }
  };

inline uint8_t relationBucketIndex(uint8_t cap) noexcept {
  return cap<=4 ? uint8_t(0) : cap<=8 ? uint8_t(1) : cap<=16 ? uint8_t(2) : uint8_t(3);
  }

inline uint8_t relationMaxCap(const SocialState& ss, uint32_t npc) noexcept {
  return (npc<ss.dutyFlags.size() && (ss.dutyFlags[npc] & DutyIsHub)!=0)
         ? uint8_t(HubRelCap) : uint8_t(OrdinaryRelCap);
  }

struct Sim;
bool takeHomeRation(Sim& sim, uint32_t npc);
bool homeGrower(const Sim& sim, uint32_t npc);
struct World;
struct Event;

// Public S6-a query and mutation API.
uint64_t                      socialRevision(const Sim& sim) noexcept;
void                          patch(Sim& sim, std::span<const Patch> patches, std::span<PatchResult> results);
const RelationSlot*           findRelation(const Sim& sim, uint32_t npc, uint32_t otherId);
int8_t                        relationAffinity(const Sim& sim, uint32_t npc, uint32_t otherId);
uint8_t                       relationTrust(const Sim& sim, uint32_t npc, uint32_t otherId);
void                          upsertRelation(Sim& sim, uint32_t npc, uint32_t otherId,
                                             int dFam, int dAff, int dTrust, int dDebt, uint8_t addRoleBits = 0);
const BeliefSlot*             economicBelief(const Sim& sim, uint32_t npc, BeliefKind kind);
bool                          addBelief(Sim& sim, uint32_t npc, const BeliefSlot& belief);
std::span<const BeliefSlot>   beliefsOf(const Sim& sim, uint32_t npc);
int32_t                       mealPrice(const Sim& sim, uint32_t merchantNpc);
int32_t                       foodPrice(const Sim& sim, uint32_t merchantNpc);
int32_t                       goodsPrice(const Sim& sim, uint32_t merchantNpc);
bool                          isOnDutyShift(const Sim& sim, uint32_t npc, Time t);
uint32_t                      dutyPartner(const Sim& sim, uint32_t npc);
std::string                   formatTraceLine(const World& world, const Event& ev);

void validateFoodDates(const SocialState&,Time now,int32_t lifetime);

} // namespace Society
