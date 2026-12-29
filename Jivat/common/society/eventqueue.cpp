#include "eventqueue.h"

#include <algorithm>
#include <utility>

namespace Society {

void EventQueue::resetMovedFrom() noexcept {
  l0Mask     = {};
  l0Summary  = 0;
  l1Mask     = {};
  l1Summary  = 0;
  l1MinValid = {};
  freeHead   = InvalidNode;
  liveCount  = 0;
  cursor     = 0;
  l0Page     = 0;
  }

EventQueue::EventQueue(EventQueue&& other) noexcept
  : nodes(std::move(other.nodes)),
    l0Head(std::move(other.l0Head)),
    l1Head(std::move(other.l1Head)),
    l1Min(std::move(other.l1Min)),
    l0Mask(other.l0Mask),
    l0Summary(other.l0Summary),
    l1Mask(other.l1Mask),
    l1Summary(other.l1Summary),
    l1MinValid(other.l1MinValid),
    activeHeap(std::move(other.activeHeap)),
    overflow(std::move(other.overflow)),
    underflow(std::move(other.underflow)),
    freeHead(other.freeHead),
    liveCount(other.liveCount),
    cursor(other.cursor),
    l0Page(other.l0Page) {
  other.resetMovedFrom();
  }

EventQueue& EventQueue::operator=(EventQueue&& other) noexcept {
  if(this==&other)
    return *this;
  nodes      = std::move(other.nodes);
  l0Head     = std::move(other.l0Head);
  l1Head     = std::move(other.l1Head);
  l1Min      = std::move(other.l1Min);
  l0Mask     = other.l0Mask;
  l0Summary  = other.l0Summary;
  l1Mask     = other.l1Mask;
  l1Summary  = other.l1Summary;
  l1MinValid = other.l1MinValid;
  activeHeap = std::move(other.activeHeap);
  overflow   = std::move(other.overflow);
  underflow  = std::move(other.underflow);
  freeHead   = other.freeHead;
  liveCount  = other.liveCount;
  cursor     = other.cursor;
  l0Page     = other.l0Page;
  other.resetMovedFrom();
  return *this;
  }

void EventQueue::ensureInitialized() {
  if(l0Head.empty()) {
    l0Head.assign(L0Size,InvalidNode);
    l1Head.assign(L1Size,InvalidNode);
    l1Min.assign(L1Size,0);
    }
  }

void EventQueue::clear() noexcept {
  nodes.clear();
  activeHeap.clear();
  overflow.clear();
  underflow.clear();
  if(!l0Head.empty())
    std::fill(l0Head.begin(),l0Head.end(),InvalidNode);
  if(!l1Head.empty())
    std::fill(l1Head.begin(),l1Head.end(),InvalidNode);
  resetMovedFrom();
  }

void EventQueue::initAt(SimTime startCursor) {
  ensureInitialized();
  const SimTime safe = startCursor<0 ? 0 : startCursor;
  cursor = safe;
  l0Page = int64_t(safe)>>L0Bits;
  }

void EventQueue::reserve(size_t cap) {
  ensureInitialized();
  if(nodes.capacity()<cap)
    nodes.reserve(cap);
  const size_t activeCap = std::min<size_t>(cap,4096);
  if(activeHeap.capacity()<activeCap)
    activeHeap.reserve(activeCap);
  }

SimTime EventQueue::slotMinL1(uint32_t slot) const noexcept {
  const uint32_t w = slot>>6;
  const uint32_t b = slot & 63u;
  const uint64_t bit = uint64_t(1)<<b;
  if((l1MinValid[w] & bit)==0) {
    const uint32_t head = l1Head[slot];
    SimTime m = nodes[head].p.time;
    for(uint32_t cur=nodes[head].next; cur!=head; cur=nodes[cur].next)
      if(nodes[cur].p.time<m)
        m = nodes[cur].p.time;
    l1Min[slot] = m;
    l1MinValid[w] |= bit;
    }
  return l1Min[slot];
  }

uint32_t EventQueue::allocNode(const Pending& p) {
  uint32_t idx = 0;
  if(freeHead!=InvalidNode) {
    idx = freeHead;
    freeHead = nodes[idx].next;
    } else {
    idx = uint32_t(nodes.size());
    nodes.emplace_back();
    }
  nodes[idx].p = p;
  ++liveCount;
  return idx;
  }

void EventQueue::freeNode(uint32_t idx) noexcept {
  nodes[idx].prev = FreeNodeSentinel;
  nodes[idx].next = freeHead;
  freeHead = idx;
  --liveCount;
  }

void EventQueue::linkBucket(uint32_t& head, uint32_t nodeIdx) noexcept {
  if(head==InvalidNode) {
    head = nodeIdx;
    nodes[nodeIdx].prev = nodeIdx;
    nodes[nodeIdx].next = nodeIdx;
    return;
    }
  const uint32_t tail = nodes[head].prev;
  nodes[nodeIdx].prev = tail;
  nodes[nodeIdx].next = head;
  nodes[tail].next    = nodeIdx;
  nodes[head].prev    = nodeIdx;
  }

void EventQueue::unlinkBucket(uint32_t& head, uint32_t nodeIdx) noexcept {
  const uint32_t p = nodes[nodeIdx].prev;
  const uint32_t n = nodes[nodeIdx].next;
  if(p==nodeIdx) {
    head = InvalidNode;
    return;
    }
  nodes[p].next = n;
  nodes[n].prev = p;
  if(head==nodeIdx)
    head = n;
  }

void EventQueue::insertNode(uint32_t nodeIdx) {
  const SimTime t = nodes[nodeIdx].p.time;
  if(t<cursor) {
    pushUnderflow(nodeIdx);
    return;
    }
  if(t==cursor && !activeHeap.empty()) {
    pushActiveHeap(nodeIdx);
    return;
    }
  const int64_t page = int64_t(t)>>L0Bits;
  if(page==l0Page) {
    const uint32_t slot = uint32_t(t) & L0Mask;
    const bool wasEmpty = l0Head[slot]==InvalidNode;
    linkBucket(l0Head[slot],nodeIdx);
    if(wasEmpty) {
      const uint32_t w = slot>>6;
      const uint32_t b = slot & 63u;
      l0Mask[w] |= (uint64_t(1)<<b);
      l0Summary |= (uint32_t(1)<<w);
      }
    return;
    }
  if(page<l0Page+int64_t(L1Size)) {
    const uint32_t slot = uint32_t(page) & L1Mask;
    const bool wasEmpty = l1Head[slot]==InvalidNode;
    linkBucket(l1Head[slot],nodeIdx);
    const uint32_t w = slot>>6;
    const uint32_t b = slot & 63u;
    const uint64_t bit = uint64_t(1)<<b;
    if(wasEmpty) {
      l1Mask[w] |= bit;
      l1Summary = uint8_t(l1Summary | uint8_t(1u<<w));
      l1Min[slot] = t;
      l1MinValid[w] |= bit;
      } else if((l1MinValid[w] & bit)!=0 && t<l1Min[slot]) {
      l1Min[slot] = t;
      }
    return;
    }
  pushOverflow(nodeIdx);
  }

void EventQueue::unlinkNode(uint32_t nodeIdx) noexcept {
  const uint32_t nxt = nodes[nodeIdx].next;
  if(nxt==InActiveHeap) {
    removeActiveHeap(nodeIdx);
    return;
    }
  if(nxt==InOverflow) {
    removeOverflow(nodeIdx);
    return;
    }
  if(nxt==InUnderflow) {
    removeUnderflow(nodeIdx);
    return;
    }
  const SimTime t = nodes[nodeIdx].p.time;
  const int64_t page = int64_t(t)>>L0Bits;
  if(page==l0Page) {
    const uint32_t slot = uint32_t(t) & L0Mask;
    unlinkBucket(l0Head[slot],nodeIdx);
    if(l0Head[slot]==InvalidNode) {
      const uint32_t w = slot>>6;
      const uint32_t b = slot & 63u;
      l0Mask[w] &= ~(uint64_t(1)<<b);
      if(l0Mask[w]==0)
        l0Summary &= ~uint32_t(1u<<w);
      }
    return;
    }
  const uint32_t slot = uint32_t(page) & L1Mask;
  unlinkBucket(l1Head[slot],nodeIdx);
  const uint32_t w = slot>>6;
  const uint32_t b = slot & 63u;
  const uint64_t bit = uint64_t(1)<<b;
  if(l1Head[slot]==InvalidNode) {
    l1Mask[w] &= ~bit;
    if(l1Mask[w]==0)
      l1Summary = uint8_t(l1Summary & ~uint32_t(1u<<w));
    l1MinValid[w] &= ~bit;
    } else if((l1MinValid[w] & bit)!=0 && t==l1Min[slot]) {
    l1MinValid[w] &= ~bit;
    }
  }

void EventQueue::cascadeL1(uint32_t l1Slot) noexcept {
  const uint32_t head = l1Head[l1Slot];
  const int64_t newPage = int64_t(nodes[head].p.time)>>L0Bits;
  l1Head[l1Slot] = InvalidNode;
  const uint32_t w = l1Slot>>6;
  const uint32_t b = l1Slot & 63u;
  const uint64_t bit = uint64_t(1)<<b;
  l1Mask[w] &= ~bit;
  if(l1Mask[w]==0)
    l1Summary = uint8_t(l1Summary & ~uint32_t(1u<<w));
  l1MinValid[w] &= ~bit;
  l0Page = newPage;
  uint32_t cur = head;
  do {
    const uint32_t nxt = nodes[cur].next;
    const uint32_t slot = uint32_t(nodes[cur].p.time) & L0Mask;
    const bool wasEmpty = l0Head[slot]==InvalidNode;
    linkBucket(l0Head[slot],cur);
    if(wasEmpty) {
      const uint32_t w0 = slot>>6;
      const uint32_t b0 = slot & 63u;
      l0Mask[w0] |= (uint64_t(1)<<b0);
      l0Summary |= (uint32_t(1)<<w0);
      }
    cur = nxt;
    } while(cur!=head);
  pullOverflow();
  }

void EventQueue::pullOverflow() noexcept {
  const int64_t limitPage = l0Page+int64_t(L1Size);
  while(!overflow.empty()) {
    const uint32_t idx = overflow[0];
    const int64_t page = int64_t(nodes[idx].p.time)>>L0Bits;
    if(page>=limitPage)
      break;
    popOverflow();
    if(page==l0Page) {
      const uint32_t slot = uint32_t(nodes[idx].p.time) & L0Mask;
      const bool wasEmpty = l0Head[slot]==InvalidNode;
      linkBucket(l0Head[slot],idx);
      if(wasEmpty) {
        const uint32_t w0 = slot>>6;
        const uint32_t b0 = slot & 63u;
        l0Mask[w0] |= (uint64_t(1)<<b0);
        l0Summary |= (uint32_t(1)<<w0);
        }
      } else {
      const uint32_t slot = uint32_t(page) & L1Mask;
      const bool wasEmpty = l1Head[slot]==InvalidNode;
      linkBucket(l1Head[slot],idx);
      const uint32_t w1 = slot>>6;
      const uint32_t b1 = slot & 63u;
      const uint64_t bit = uint64_t(1)<<b1;
      const SimTime t = nodes[idx].p.time;
      if(wasEmpty) {
        l1Mask[w1] |= bit;
        l1Summary = uint8_t(l1Summary | uint8_t(1u<<w1));
        l1Min[slot] = t;
        l1MinValid[w1] |= bit;
        } else if((l1MinValid[w1] & bit)!=0 && t<l1Min[slot]) {
        l1Min[slot] = t;
        }
      }
    }
  }

uint32_t EventQueue::push(const Pending& p) {
  ensureInitialized();
  const uint32_t idx = allocNode(p);
  insertNode(idx);
  return idx;
  }

void EventQueue::replace(uint32_t nodeIdx, const Pending& p) {
  unlinkNode(nodeIdx);
  nodes[nodeIdx].p = p;
  insertNode(nodeIdx);
  }

void EventQueue::erase(uint32_t nodeIdx) noexcept {
  unlinkNode(nodeIdx);
  freeNode(nodeIdx);
  }

Pending EventQueue::popMin() {
  if(!underflow.empty()) {
    const uint32_t idx = popUnderflow();
    const Pending p = nodes[idx].p;
    freeNode(idx);
    return p;
    }
  if(!activeHeap.empty()) {
    const uint32_t idx = popActiveHeap();
    const Pending p = nodes[idx].p;
    freeNode(idx);
    return p;
    }
  uint32_t slot = firstL0Slot(uint32_t(cursor) & L0Mask);
  if(slot==InvalidNode) {
    if(l1Summary!=0) {
      cascadeL1(firstL1Slot(uint32_t(l0Page) & L1Mask));
      } else {
      l0Page = int64_t(nodes[overflow[0]].p.time)>>L0Bits;
      pullOverflow();
      }
    slot = firstL0Slot(0);
    }
  cursor = SimTime((l0Page<<L0Bits)+int64_t(slot));
  const uint32_t head = l0Head[slot];
  l0Head[slot] = InvalidNode;
  const uint32_t w = slot>>6;
  const uint32_t b = slot & 63u;
  l0Mask[w] &= ~(uint64_t(1)<<b);
  if(l0Mask[w]==0)
    l0Summary &= ~uint32_t(1u<<w);
  if(nodes[head].next==head) {
    const Pending p = nodes[head].p;
    freeNode(head);
    return p;
    }
  uint32_t cur = head;
  do {
    const uint32_t nxt = nodes[cur].next;
    nodes[cur].prev = uint32_t(activeHeap.size());
    nodes[cur].next = InActiveHeap;
    activeHeap.push_back(cur);
    cur = nxt;
    } while(cur!=head);
  heapifyActive();
  const uint32_t idx = popActiveHeap();
  const Pending p = nodes[idx].p;
  freeNode(idx);
  return p;
  }

void EventQueue::collectSorted(std::vector<Pending>& out) const {
  out.clear();
  if(liveCount==0)
    return;
  out.reserve(liveCount);
  for(const auto& n:nodes)
    if(n.prev!=FreeNodeSentinel)
      out.push_back(n.p);
  std::sort(out.begin(),out.end(),[](const Pending& a, const Pending& b) {
    return a.time!=b.time ? a.time<b.time : a.seq<b.seq;
    });
  }

void EventQueue::collectLiveIndices(std::vector<uint32_t>& out) const {
  out.clear();
  if(liveCount==0)
    return;
  out.reserve(liveCount);
  for(size_t i=0; i<nodes.size(); ++i)
    if(nodes[i].prev!=FreeNodeSentinel)
      out.push_back(uint32_t(i));
  }

// --- 4-ary heap helpers --------------------------------------------------------------------------------------

void EventQueue::siftUpActive(size_t pos) noexcept {
  const uint32_t nodeIdx = activeHeap[pos];
  const Seq key = nodes[nodeIdx].p.seq;
  while(pos>0) {
    const size_t parent = (pos-1)>>2;
    const uint32_t pIdx = activeHeap[parent];
    if(!(key<nodes[pIdx].p.seq))
      break;
    activeHeap[pos] = pIdx;
    nodes[pIdx].prev = uint32_t(pos);
    pos = parent;
    }
  activeHeap[pos] = nodeIdx;
  nodes[nodeIdx].prev = uint32_t(pos);
  }

void EventQueue::siftDownActive(size_t pos) noexcept {
  const size_t m = activeHeap.size();
  const uint32_t nodeIdx = activeHeap[pos];
  const Seq key = nodes[nodeIdx].p.seq;
  for(;;) {
    const size_t c0 = (pos<<2)+1;
    if(c0>=m)
      break;
    size_t best = c0;
    Seq bestKey = nodes[activeHeap[c0]].p.seq;
    const size_t end = std::min(c0+4,m);
    for(size_t c=c0+1; c<end; ++c) {
      const Seq ck = nodes[activeHeap[c]].p.seq;
      if(ck<bestKey) {
        best = c;
        bestKey = ck;
        }
      }
    if(!(bestKey<key))
      break;
    const uint32_t bIdx = activeHeap[best];
    activeHeap[pos] = bIdx;
    nodes[bIdx].prev = uint32_t(pos);
    pos = best;
    }
  activeHeap[pos] = nodeIdx;
  nodes[nodeIdx].prev = uint32_t(pos);
  }

void EventQueue::pushActiveHeap(uint32_t nodeIdx) {
  const size_t pos = activeHeap.size();
  nodes[nodeIdx].prev = uint32_t(pos);
  nodes[nodeIdx].next = InActiveHeap;
  activeHeap.push_back(nodeIdx);
  siftUpActive(pos);
  }

void EventQueue::heapifyActive() noexcept {
  const size_t m = activeHeap.size();
  if(m<2)
    return;
  for(size_t i=((m-2)>>2)+1; i>0; ) {
    --i;
    siftDownActive(i);
    }
  }

uint32_t EventQueue::popActiveHeap() noexcept {
  const uint32_t top = activeHeap[0];
  const uint32_t last = activeHeap.back();
  activeHeap.pop_back();
  if(!activeHeap.empty()) {
    activeHeap[0] = last;
    nodes[last].prev = 0;
    siftDownActive(0);
    }
  return top;
  }

void EventQueue::removeActiveHeap(uint32_t nodeIdx) noexcept {
  const size_t pos = nodes[nodeIdx].prev;
  const uint32_t last = activeHeap.back();
  activeHeap.pop_back();
  if(pos<activeHeap.size()) {
    activeHeap[pos] = last;
    nodes[last].prev = uint32_t(pos);
    if(pos>0 && nodes[last].p.seq<nodes[activeHeap[(pos-1)>>2]].p.seq)
      siftUpActive(pos); else
      siftDownActive(pos);
    }
  }

void EventQueue::siftUpOverflow(size_t pos) noexcept {
  const uint32_t nodeIdx = overflow[pos];
  while(pos>0) {
    const size_t parent = (pos-1)>>2;
    const uint32_t pIdx = overflow[parent];
    if(!timeSeqLess(nodeIdx,pIdx))
      break;
    overflow[pos] = pIdx;
    nodes[pIdx].prev = uint32_t(pos);
    pos = parent;
    }
  overflow[pos] = nodeIdx;
  nodes[nodeIdx].prev = uint32_t(pos);
  }

void EventQueue::siftDownOverflow(size_t pos) noexcept {
  const size_t m = overflow.size();
  const uint32_t nodeIdx = overflow[pos];
  for(;;) {
    const size_t c0 = (pos<<2)+1;
    if(c0>=m)
      break;
    size_t best = c0;
    const size_t end = std::min(c0+4,m);
    for(size_t c=c0+1; c<end; ++c)
      if(timeSeqLess(overflow[c],overflow[best]))
        best = c;
    if(!timeSeqLess(overflow[best],nodeIdx))
      break;
    const uint32_t bIdx = overflow[best];
    overflow[pos] = bIdx;
    nodes[bIdx].prev = uint32_t(pos);
    pos = best;
    }
  overflow[pos] = nodeIdx;
  nodes[nodeIdx].prev = uint32_t(pos);
  }

void EventQueue::pushOverflow(uint32_t nodeIdx) {
  const size_t pos = overflow.size();
  nodes[nodeIdx].prev = uint32_t(pos);
  nodes[nodeIdx].next = InOverflow;
  overflow.push_back(nodeIdx);
  siftUpOverflow(pos);
  }

uint32_t EventQueue::popOverflow() noexcept {
  const uint32_t top = overflow[0];
  const uint32_t last = overflow.back();
  overflow.pop_back();
  if(!overflow.empty()) {
    overflow[0] = last;
    nodes[last].prev = 0;
    siftDownOverflow(0);
    }
  return top;
  }

void EventQueue::removeOverflow(uint32_t nodeIdx) noexcept {
  const size_t pos = nodes[nodeIdx].prev;
  const uint32_t last = overflow.back();
  overflow.pop_back();
  if(pos<overflow.size()) {
    overflow[pos] = last;
    nodes[last].prev = uint32_t(pos);
    if(pos>0 && timeSeqLess(last,overflow[(pos-1)>>2]))
      siftUpOverflow(pos); else
      siftDownOverflow(pos);
    }
  }

void EventQueue::siftUpUnderflow(size_t pos) noexcept {
  const uint32_t nodeIdx = underflow[pos];
  while(pos>0) {
    const size_t parent = (pos-1)>>2;
    const uint32_t pIdx = underflow[parent];
    if(!timeSeqLess(nodeIdx,pIdx))
      break;
    underflow[pos] = pIdx;
    nodes[pIdx].prev = uint32_t(pos);
    pos = parent;
    }
  underflow[pos] = nodeIdx;
  nodes[nodeIdx].prev = uint32_t(pos);
  }

void EventQueue::siftDownUnderflow(size_t pos) noexcept {
  const size_t m = underflow.size();
  const uint32_t nodeIdx = underflow[pos];
  for(;;) {
    const size_t c0 = (pos<<2)+1;
    if(c0>=m)
      break;
    size_t best = c0;
    const size_t end = std::min(c0+4,m);
    for(size_t c=c0+1; c<end; ++c)
      if(timeSeqLess(underflow[c],underflow[best]))
        best = c;
    if(!timeSeqLess(underflow[best],nodeIdx))
      break;
    const uint32_t bIdx = underflow[best];
    underflow[pos] = bIdx;
    nodes[bIdx].prev = uint32_t(pos);
    pos = best;
    }
  underflow[pos] = nodeIdx;
  nodes[nodeIdx].prev = uint32_t(pos);
  }

void EventQueue::pushUnderflow(uint32_t nodeIdx) {
  const size_t pos = underflow.size();
  nodes[nodeIdx].prev = uint32_t(pos);
  nodes[nodeIdx].next = InUnderflow;
  underflow.push_back(nodeIdx);
  siftUpUnderflow(pos);
  }

uint32_t EventQueue::popUnderflow() noexcept {
  const uint32_t top = underflow[0];
  const uint32_t last = underflow.back();
  underflow.pop_back();
  if(!underflow.empty()) {
    underflow[0] = last;
    nodes[last].prev = 0;
    siftDownUnderflow(0);
    }
  return top;
  }

void EventQueue::removeUnderflow(uint32_t nodeIdx) noexcept {
  const size_t pos = nodes[nodeIdx].prev;
  const uint32_t last = underflow.back();
  underflow.pop_back();
  if(pos<underflow.size()) {
    underflow[pos] = last;
    nodes[last].prev = uint32_t(pos);
    if(pos>0 && timeSeqLess(last,underflow[(pos-1)>>2]))
      siftUpUnderflow(pos); else
      siftDownUnderflow(pos);
    }
  }

bool EventQueue::validateStructure() const noexcept {
  if(cursor<0 || l0Page!=(int64_t(cursor)>>L0Bits))
    return false;
  if(liveCount==0) {
    if(!underflow.empty() || !activeHeap.empty() || !overflow.empty() || l0Summary!=0 || l1Summary!=0)
      return false;
    for(uint32_t h:l0Head)
      if(h!=InvalidNode)
        return false;
    for(uint32_t h:l1Head)
      if(h!=InvalidNode)
        return false;
    } else {
    if(l0Head.size()!=L0Size || l1Head.size()!=L1Size || l1Min.size()!=L1Size)
      return false;
    }

  std::vector<uint8_t> seen(nodes.size(),0u);
  size_t freeCount = 0;
  for(uint32_t cur=freeHead; cur!=InvalidNode; cur=nodes[cur].next) {
    if(cur>=nodes.size() || nodes[cur].prev!=FreeNodeSentinel || seen[cur]!=0u)
      return false;
    seen[cur] = 1u;
    ++freeCount;
    }
  if(liveCount+freeCount!=nodes.size())
    return false;

  size_t visitedLive = 0;
  for(size_t i=0; i<underflow.size(); ++i) {
    const uint32_t idx = underflow[i];
    if(idx>=nodes.size() || seen[idx]!=0u || nodes[idx].next!=InUnderflow || nodes[idx].prev!=uint32_t(i) ||
       nodes[idx].p.time>=cursor)
      return false;
    if(i>0 && timeSeqLess(idx,underflow[(i-1)>>2]))
      return false;
    seen[idx] = 1u;
    ++visitedLive;
    }
  for(size_t i=0; i<activeHeap.size(); ++i) {
    const uint32_t idx = activeHeap[i];
    if(idx>=nodes.size() || seen[idx]!=0u || nodes[idx].next!=InActiveHeap || nodes[idx].prev!=uint32_t(i) ||
       nodes[idx].p.time!=cursor)
      return false;
    if(i>0 && nodes[idx].p.seq<nodes[activeHeap[(i-1)>>2]].p.seq)
      return false;
    seen[idx] = 1u;
    ++visitedLive;
    }
  const int64_t limitPage = l0Page+int64_t(L1Size);
  for(size_t i=0; i<overflow.size(); ++i) {
    const uint32_t idx = overflow[i];
    if(idx>=nodes.size() || seen[idx]!=0u || nodes[idx].next!=InOverflow || nodes[idx].prev!=uint32_t(i) ||
       (int64_t(nodes[idx].p.time)>>L0Bits)<limitPage)
      return false;
    if(i>0 && timeSeqLess(idx,overflow[(i-1)>>2]))
      return false;
    seen[idx] = 1u;
    ++visitedLive;
    }

  const uint32_t curL0Slot = uint32_t(cursor) & L0Mask;
  if(!l0Head.empty()) {
    uint32_t expectedSum = 0;
    for(uint32_t w=0; w<32u; ++w) {
      uint64_t expectedWord = 0;
      for(uint32_t b=0; b<64u; ++b) {
        const uint32_t s = (w<<6) | b;
        const uint32_t head = l0Head[s];
        if(head==InvalidNode)
          continue;
        if(s<curL0Slot || (s==curL0Slot && !activeHeap.empty()) || head>=nodes.size())
          return false;
        expectedWord |= (uint64_t(1)<<b);
        uint32_t cur = head, prev = nodes[head].prev;
        do {
          if(cur>=nodes.size() || seen[cur]!=0u || nodes[cur].prev!=prev ||
             (int64_t(nodes[cur].p.time)>>L0Bits)!=l0Page || (uint32_t(nodes[cur].p.time) & L0Mask)!=s ||
             nodes[cur].p.time<cursor)
            return false;
          seen[cur] = 1u;
          ++visitedLive;
          prev = cur;
          cur = nodes[cur].next;
          } while(cur!=head);
        if(prev!=nodes[head].prev)
          return false;
        }
      if(l0Mask[w]!=expectedWord)
        return false;
      if(expectedWord!=0)
        expectedSum |= (uint32_t(1)<<w);
      }
    if(l0Summary!=expectedSum)
      return false;
    }

  const uint32_t curL1Slot = uint32_t(l0Page) & L1Mask;
  if(!l1Head.empty()) {
    uint8_t expectedSum = 0;
    for(uint32_t w=0; w<8u; ++w) {
      uint64_t expectedWord = 0;
      for(uint32_t b=0; b<64u; ++b) {
        const uint32_t s = (w<<6) | b;
        const uint32_t head = l1Head[s];
        if(head==InvalidNode) {
          if((l1MinValid[w] & (uint64_t(1)<<b))!=0)
            return false;
          continue;
          }
        if(s==curL1Slot || head>=nodes.size())
          return false;
        expectedWord |= (uint64_t(1)<<b);
        SimTime minT = nodes[head].p.time;
        uint32_t cur = head, prev = nodes[head].prev;
        do {
          if(cur>=nodes.size() || seen[cur]!=0u || nodes[cur].prev!=prev)
            return false;
          const int64_t page = int64_t(nodes[cur].p.time)>>L0Bits;
          if(page<=l0Page || page>=limitPage || (uint32_t(page) & L1Mask)!=s)
            return false;
          if(nodes[cur].p.time<minT)
            minT = nodes[cur].p.time;
          seen[cur] = 1u;
          ++visitedLive;
          prev = cur;
          cur = nodes[cur].next;
          } while(cur!=head);
        if(prev!=nodes[head].prev)
          return false;
        if((l1MinValid[w] & (uint64_t(1)<<b))!=0 && l1Min[s]!=minT)
          return false;
        }
      if(l1Mask[w]!=expectedWord)
        return false;
      if(expectedWord!=0)
        expectedSum = uint8_t(expectedSum | uint8_t(1u<<w));
      }
    if(l1Summary!=expectedSum)
      return false;
    }

  return visitedLive==liveCount;
  }

}
