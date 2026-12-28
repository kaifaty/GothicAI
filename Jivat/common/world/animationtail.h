#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string_view>
#include <type_traits>
#include <vector>

// The main-thread loops after the parallel animation pass (WorldObjects::updateAnimation): faces, melee
// shadow bodies, melee contacts and the logical bodies, each in the order of the NPC array. The pass
// decides for each NPC, while it has it in cache, which of these steps can change anything (its plan,
// Npc::animationTailPlan); the loops pass the others over without reading them.
//
// The plan holds while nothing has changed an NPC since the pass. Two things can: a melee window (its
// contacts run damage scripts, which may change, add or remove any NPC) and an animation update of an NPC on
// the main thread (a sync on read, a forced update of a teleport). Either marks the plan stale; the loops
// then go on as the full loops: every NPC, followed by its pointer through insertions and removals.
namespace AnimationTail {

enum Step : uint8_t {
  Face       = 1,  // MdlVisual::updateFace: an own head's face, or the eye probe's subject
  Shadow     = 2,  // Npc::updateMeleeShadow
  Contacts   = 4,  // Npc::resolveMeleeContacts: an open melee window
  Logic      = 8,  // Npc::syncLogicalBodyState
  CellChange = 16, // WorldObjects::noteNpcCellChange recorded lock-free during the parallel pass
  All        = Face|Shadow|Contacts|Logic,
  };

namespace Detail {
extern std::atomic<bool> watching, touched;
}

// Main thread: begin() right after the pass, end() after the last loop.
void begin();
void end();
// Something changed an NPC after the pass: the rest of the loops run in full.
inline void touch() { Detail::touched.store(true,std::memory_order_relaxed); }
inline bool stale() { return Detail::touched.load(std::memory_order_relaxed); }
// Npc::updateAnimation: between begin() and end() any animation update makes the plan stale.
inline void noteAnimationUpdate() {
  if(Detail::watching.load(std::memory_order_relaxed))
    touch();
  }

// JIVAT_ANIM_TAIL_CHECK=1: every step the plan skips runs the old way instead and is compared;
// at exit stderr gets "[anim-tail-check] checked=<N> mismatched=<M>" and the first NPC that differed.
bool checking();
void checked(const char* step, std::string_view npc, bool same);
uint64_t checkedCount();
uint64_t mismatchedCount();
std::string_view firstMismatchNpc();
std::string_view firstMismatchStep();
// The summary line once per process: at exit, or earlier from a path that leaves with _exit (the body runner).
void reportCheck();

// Runs `run(item,planned)` over the items in their order. A step may add, remove or move items: the loop
// follows the current item by its pointer, as the full loops always did. While the plan holds (not stale,
// the array as the pass saw it), an item whose plan lacks `step` is passed over without reading it, or,
// when checking, given to `skipped(item)`. `planned` tells `run` that the plan chose it; otherwise `run`
// applies the full loop's own rules.
template<class T, class Run, class Skipped>
void loop(std::vector<std::unique_ptr<T>>& items, const std::vector<uint8_t>& plan, uint8_t step,
          Run&& run, Skipped&& skipped, uint8_t anyStep = All) {
  const bool check = checking();
  if(!check && !stale() && items.size()==plan.size() && (anyStep&step)==0)
    return;
  const uint64_t stepMask64 = uint64_t(step)*0x0101010101010101ULL;
  for(size_t i=0; i<items.size();) {
    const bool planned = !stale() && items.size()==plan.size();
    if(planned && !check) {
      const size_t n = plan.size();
      const uint8_t* p = plan.data();
      while(i+8<=n) {
        uint64_t word = 0;
        std::memcpy(&word,p+i,sizeof(word));
        const uint64_t bits = word&stepMask64;
        if(bits!=0) {
          if constexpr(std::endian::native==std::endian::little)
            i += size_t(std::countr_zero(bits))>>3;
          else
            while((p[i]&step)==0) ++i;
          break;
          }
        i += 8;
        }
      if(i+8>n)
        while(i<n && (p[i]&step)==0)
          ++i;
      if(i>=n)
        break;
      }
    const bool skip = planned && (plan[i]&step)==0;
    if(skip && !check) {
      ++i;
      continue;
      }
    T* item = items[i].get();
    const size_t count = items.size();
    if(skip)
      skipped(*item);
    else if constexpr(std::is_invocable_v<Run,T&,bool,size_t>)
      run(*item,planned,i);
    else
      run(*item,planned);
    if(items.size()!=count)
      touch();
    if(i<items.size() && items[i].get()==item) {
      ++i;
      continue;
      }
    touch();
    for(size_t at=0; at<items.size(); ++at)
      if(items[at].get()==item) {
        i = at+1;
        break;
        }
    }
  }

// Sparse fast path when only a sorted subset of indices (`activeIndices`, e.g. nativePoseIndices)
// participated in the animation pass. Visits only `activeIndices` while the plan holds; falls back
// seamlessly to pointer-following full iteration if any step mutates `items` or marks the plan stale.
template<class T, class Run, class Skipped>
void loopSparse(std::vector<std::unique_ptr<T>>& items, const std::vector<size_t>& activeIndices,
                const std::vector<uint8_t>& plan, uint8_t step,
                Run&& run, Skipped&& skipped, uint8_t anyStep = All) {
  const bool check = checking();
  if(check || stale() || items.size()!=plan.size()) {
    loop(items,plan,step,std::forward<Run>(run),std::forward<Skipped>(skipped),anyStep);
    return;
    }
  if((anyStep&step)==0)
    return;
  for(size_t k=0; k<activeIndices.size(); ++k) {
    const size_t i = activeIndices[k];
    if(i>=items.size())
      break;
    if((plan[i]&step)==0)
      continue;
    T* item = items[i].get();
    const size_t count = items.size();
    if constexpr(std::is_invocable_v<Run,T&,bool,size_t>)
      run(*item,true,i);
    else
      run(*item,true);
    if(items.size()!=count || i>=items.size() || items[i].get()!=item || stale()) {
      touch();
      size_t next = i;
      if(i<items.size() && items[i].get()==item) {
        next = i+1;
        } else {
        for(size_t at=0; at<items.size(); ++at)
          if(items[at].get()==item) {
            next = at+1;
            break;
            }
        }
      for(size_t j=next; j<items.size();) {
        T* cur = items[j].get();
        const size_t cnt = items.size();
        if constexpr(std::is_invocable_v<Run,T&,bool,size_t>)
          run(*cur,false,j);
        else
          run(*cur,false);
        if(items.size()!=cnt)
          touch();
        if(j<items.size() && items[j].get()==cur) {
          ++j;
          continue;
          }
        touch();
        for(size_t at=0; at<items.size(); ++at)
          if(items[at].get()==cur) {
            j = at+1;
            break;
            }
        }
      return;
      }
    }
  }

}
