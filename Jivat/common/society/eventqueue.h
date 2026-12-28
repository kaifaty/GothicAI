#pragma once

// 2-level hierarchical timing wheel with intrusive 4-byte node handles and O(1) bitmask peek.
// Pure C++20 STL only (Jivat/common/society/README.md).

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <vector>

namespace Society {

using Time    = int64_t;
using SimTime = int32_t;
using Seq     = uint32_t;

// What the queue holds: per NPC at most one routine change, one state end, one body event (an arrival or a
// follow-on state), one need event and one activity/recheck event in force; single-active events (Arrival, Settle,
// Need, Activity, Recheck) are updated or cancelled in place via 4-byte intrusive node handles (zero tombstones).
struct Pending {
  // RoutineChange: the entry in force changes (the timeline); Begin: the state's end has passed and the next state
  // starts (StartDelay after stateEnd); Arrival, Settle: body events; Need: a level may cross a threshold;
  // Activity: a chosen activity's end or the end of its least time with a decision deferred; Recheck: a decider's
  // check whether a need in want is still not filled by what it does (decisions.recheck after its last decision).
  enum Kind : uint8_t { RoutineChange = 0, Arrival = 1, Begin = 2, Settle = 3, Need = 4, Activity = 5, Recheck = 6, Social = 7 };
  static constexpr uint32_t MaxNpc = (1u<<29)-1u;
  SimTime  time    = 0;
  Seq      seq     = 0;
  uint32_t npcKind = 0; // low 29 bits: npc index (< 536M/region); high 3 bits: Kind (0..7)

  static constexpr Pending make(SimTime t, Seq s, uint32_t n, Kind k) noexcept {
    return {t, s, (n & MaxNpc) | (uint32_t(k)<<29)};
    }
  constexpr uint32_t npc() const noexcept { return npcKind & MaxNpc; }
  constexpr Kind     kind() const noexcept { return Kind(npcKind>>29); }
  };
static_assert(sizeof(Pending)==12,"Pending queue entry must stay 12 bytes");

struct WheelNode {
  Pending  p{};
  uint32_t prev = 0; // circular DLL prev in L0/L1, heap index in activeHeap/overflow/underflow, or FreeNodeSentinel
  uint32_t next = 0; // circular DLL next in L0/L1, InActiveHeap/InOverflow/InUnderflow, or freeHead link
  };
static_assert(sizeof(WheelNode)==20,"WheelNode must stay 20 bytes");
static_assert(std::is_trivially_copyable_v<WheelNode>);

struct EventQueueContractAccess;

class EventQueue {
  public:
    static constexpr uint32_t L0Bits = 11;
    static constexpr uint32_t L0Size = 1u << L0Bits; // 2048 seconds (~34.13 min)
    static constexpr uint32_t L0Mask = L0Size - 1u;
    static constexpr uint32_t L1Bits = 9;
    static constexpr uint32_t L1Size = 1u << L1Bits; // 512 * 2048s (~12.14 days)
    static constexpr uint32_t L1Mask = L1Size - 1u;

    static constexpr uint32_t InvalidNode      = 0xFFFFFFFFu;
    static constexpr uint32_t InActiveHeap     = 0xFFFFFFFEu;
    static constexpr uint32_t InOverflow       = 0xFFFFFFFDu;
    static constexpr uint32_t InUnderflow      = 0xFFFFFFFCu;
    static constexpr uint32_t FreeNodeSentinel = 0xFFFFFFFBu;

    EventQueue() = default;
    EventQueue(const EventQueue&) = default;
    EventQueue& operator=(const EventQueue&) = default;
    EventQueue(EventQueue&& other) noexcept;
    EventQueue& operator=(EventQueue&& other) noexcept;

    bool   empty() const noexcept { return liveCount==0; }
    size_t size()  const noexcept { return liveCount; }
    size_t nodeCount() const noexcept { return nodes.size(); }

    const WheelNode& node(uint32_t idx) const noexcept { return nodes[idx]; }
    bool isLive(uint32_t idx) const noexcept { return idx<nodes.size() && nodes[idx].prev!=FreeNodeSentinel; }
    void setNodeSeq(uint32_t idx, Seq s) noexcept { nodes[idx].p.seq = s; }

    void clear() noexcept;
    void initAt(SimTime startCursor);
    void reserve(size_t cap);

    uint32_t push(const Pending& p);
    void     replace(uint32_t nodeIdx, const Pending& p);
    void     erase(uint32_t nodeIdx) noexcept;
    Pending  popMin();

    Time minTime() const noexcept {
      if(liveCount==0)
        return std::numeric_limits<Time>::max();
      Time best = std::numeric_limits<Time>::max();
      if(!underflow.empty())
        best = Time(nodes[underflow[0]].p.time);
      if(!activeHeap.empty())
        return std::min(best,Time(cursor));
      if(l0Summary!=0) {
        const uint32_t slot = firstL0Slot(uint32_t(cursor) & L0Mask);
        if(slot!=InvalidNode)
          return std::min(best,(l0Page<<L0Bits)+int64_t(slot));
        }
      if(l1Summary!=0) {
        const uint32_t slot = firstL1Slot(uint32_t(l0Page) & L1Mask);
        if(slot!=InvalidNode)
          return std::min(best,Time(slotMinL1(slot)));
        }
      if(!overflow.empty())
        return std::min(best,Time(nodes[overflow[0]].p.time));
      return best;
      }

    void   collectSorted(std::vector<Pending>& out) const;
    void   collectLiveIndices(std::vector<uint32_t>& out) const;
    bool   validateStructure() const noexcept;
    size_t memoryBytes() const noexcept {
      return nodes.capacity()*sizeof(WheelNode)+
             l0Head.capacity()*sizeof(uint32_t)+
             l1Head.capacity()*sizeof(uint32_t)+
             l1Min.capacity()*sizeof(SimTime)+
             activeHeap.capacity()*sizeof(uint32_t)+
             overflow.capacity()*sizeof(uint32_t)+
             underflow.capacity()*sizeof(uint32_t);
      }

  private:
    friend struct EventQueueContractAccess;

    std::vector<WheelNode>       nodes;
    std::vector<uint32_t>        l0Head;
    std::vector<uint32_t>        l1Head;
    mutable std::vector<SimTime> l1Min;
    std::array<uint64_t,32>      l0Mask{};
    uint32_t                     l0Summary = 0;
    std::array<uint64_t,8>       l1Mask{};
    uint8_t                      l1Summary = 0;
    mutable std::array<uint64_t,8> l1MinValid{};
    std::vector<uint32_t>        activeHeap;
    std::vector<uint32_t>        overflow;
    std::vector<uint32_t>        underflow;
    uint32_t                     freeHead  = InvalidNode;
    size_t                       liveCount = 0;
    SimTime                      cursor    = 0;
    int64_t                      l0Page    = 0;

    void ensureInitialized();
    void resetMovedFrom() noexcept;

    uint32_t firstL0Slot(uint32_t startSlot) const noexcept {
      if(l0Summary==0)
        return InvalidNode;
      const uint32_t w0 = startSlot>>6;
      const uint32_t b0 = startSlot & 63u;
      const uint64_t curWord = l0Mask[w0] & (~uint64_t(0)<<b0);
      if(curWord!=0)
        return (w0<<6) | uint32_t(std::countr_zero(curWord));
      if(w0<31u) {
        const uint32_t hiSummary = l0Summary & (~uint32_t(0)<<(w0+1u));
        if(hiSummary!=0) {
          const uint32_t w = uint32_t(std::countr_zero(hiSummary));
          return (w<<6) | uint32_t(std::countr_zero(l0Mask[w]));
          }
        }
      return InvalidNode;
      }

    uint32_t firstL1Slot(uint32_t curSlot) const noexcept {
      if(l1Summary==0)
        return InvalidNode;
      const uint32_t w1 = curSlot>>6;
      const uint32_t b1 = curSlot & 63u;
      if(b1<63u) {
        const uint64_t hiWord = l1Mask[w1] & (~uint64_t(0)<<(b1+1u));
        if(hiWord!=0)
          return (w1<<6) | uint32_t(std::countr_zero(hiWord));
        }
      if(w1<7u) {
        const uint8_t hiSum = uint8_t(l1Summary & uint32_t(0xFFu<<(w1+1u)));
        if(hiSum!=0) {
          const uint32_t w = uint32_t(std::countr_zero(uint32_t(hiSum)));
          return (w<<6) | uint32_t(std::countr_zero(l1Mask[w]));
          }
        }
      const uint8_t loSum = uint8_t(l1Summary & uint32_t((1u<<(w1+1u))-1u));
      if(loSum!=0) {
        const uint32_t w = uint32_t(std::countr_zero(uint32_t(loSum)));
        return (w<<6) | uint32_t(std::countr_zero(l1Mask[w]));
        }
      return InvalidNode;
      }

    SimTime slotMinL1(uint32_t slot) const noexcept;

    uint32_t allocNode(const Pending& p);
    void     freeNode(uint32_t idx) noexcept;
    void     linkBucket(uint32_t& head, uint32_t nodeIdx) noexcept;
    void     unlinkBucket(uint32_t& head, uint32_t nodeIdx) noexcept;
    void     insertNode(uint32_t nodeIdx);
    void     unlinkNode(uint32_t nodeIdx) noexcept;
    void     cascadeL1(uint32_t l1Slot) noexcept;
    void     pullOverflow() noexcept;

    bool timeSeqLess(uint32_t a, uint32_t b) const noexcept {
      const Pending& pa = nodes[a].p;
      const Pending& pb = nodes[b].p;
      return pa.time!=pb.time ? pa.time<pb.time : pa.seq<pb.seq;
      }

    void     pushActiveHeap(uint32_t nodeIdx);
    void     heapifyActive() noexcept;
    uint32_t popActiveHeap() noexcept;
    void     removeActiveHeap(uint32_t nodeIdx) noexcept;
    void     siftUpActive(size_t pos) noexcept;
    void     siftDownActive(size_t pos) noexcept;

    void     pushOverflow(uint32_t nodeIdx);
    uint32_t popOverflow() noexcept;
    void     removeOverflow(uint32_t nodeIdx) noexcept;
    void     siftUpOverflow(size_t pos) noexcept;
    void     siftDownOverflow(size_t pos) noexcept;

    void     pushUnderflow(uint32_t nodeIdx);
    uint32_t popUnderflow() noexcept;
    void     removeUnderflow(uint32_t nodeIdx) noexcept;
    void     siftUpUnderflow(size_t pos) noexcept;
    void     siftDownUnderflow(size_t pos) noexcept;
  };

}
