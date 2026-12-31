#include <unordered_set>
#include "utils/ascii.h"
#include "animation.h"
#include "clipcache.h"
#include "xsoma_sidecar.h"
#include "bowdraw.h"

#include <Tempest/Log>
#include <cmath>

#include "utils/string_frm.h"
#include "resources.h"
#include "animationsound.h"
#include "animationpfx.h"
#include "stopfoot.h"
#include "transend.h"
#include "animsample.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>

using namespace Tempest;

namespace {

uint64_t splitMix64(uint64_t x) noexcept {
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
  }

uint64_t generateHashSeed(const void* self) {
  std::random_device rd;
  const uint64_t r0 = static_cast<uint64_t>(rd());
  const uint64_t r1 = static_cast<uint64_t>(rd());
  const uint64_t t  = static_cast<uint64_t>(
      std::chrono::steady_clock::now().time_since_epoch().count());
  const uint64_t p  = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(self));
  uint64_t seed = splitMix64((r0 << 32) ^ r1 ^ t);
  seed = splitMix64(seed ^ p);
  if(seed == 0)
    seed = 0x9e3779b97f4a7c15ull;
  return seed;
  }

uint64_t keyedHash64(std::string_view sv, uint64_t seed) noexcept {
  uint64_t h = seed ^ (static_cast<uint64_t>(sv.size()) * 0x9e3779b97f4a7c15ull);
  const char* p = sv.data();
  size_t len    = sv.size();
  while(len >= 8) {
    uint64_t w = 0;
    std::memcpy(&w, p, sizeof(w));
    h ^= w;
    h *= 0xbf58476d1ce4e5b9ull;
    h ^= h >> 31;
    p += 8;
    len -= 8;
    }
  if(len > 0) {
    uint64_t tail = 0;
    std::memcpy(&tail, p, len);
    h ^= tail;
    h *= 0xbf58476d1ce4e5b9ull;
    }
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 33;
  h *= 0xc4ceb9fe1a85ec53ull;
  h ^= h >> 33;
  return h;
  }

size_t stringHeapBytes(const std::string& s) noexcept {
  static const size_t ssoCap = std::string().capacity();
  return s.capacity() > ssoCap ? (s.capacity() + 1) : 0;
  }

}

size_t Animation::hashTableCapacity(size_t count) noexcept {
  if(count == 0 || count > std::numeric_limits<size_t>::max() / 4 || count > MaxIndexedSequences)
    return 0;
  size_t cap = 16;
  const size_t minCap = count * 2;
  while(cap < minCap)
    cap <<= 1;
  return cap;
  }

static void setupTime(std::vector<uint64_t>& t0,const std::vector<int32_t>& inp,float fps){
  t0.resize(inp.size());
  for(size_t i=0;i<inp.size();++i){
    t0[i] = uint64_t(float(inp[i])*1000.f/fps);
    }
  }

static uint64_t frameClamp(int32_t frame,uint32_t first,uint32_t numFrames,uint32_t last) {
  if(frame<int(first))
    return 0;
  if(frame>=int(first+numFrames))
    return numFrames-1; //workaround for gin, water, milk
  if(frame>int(last))
    return last-first;
  return uint64_t(frame)-first;
  }

Animation::Animation(asset::ModelScript& p, std::string_view name, const bool ignoreErrChunks)
  :Animation(p,name,ignoreErrChunks,std::vector<asset::ModelAnimation>{}) {
  }

Animation::Animation(asset::ModelScript& p, std::string_view name, const bool ignoreErrChunks,
                     const std::vector<asset::ModelAnimation>& preloadedOverrides) {
  (void)ignoreErrChunks;
  ref = std::move(p.aliases);

  for(auto& ani : p.animations) {
    auto preIt = std::find_if(preloadedOverrides.begin(), preloadedOverrides.end(),
                              [&](const asset::ModelAnimation& m) { return m.name == ani.name; });
    Sequence* seqPtr = nullptr;
    if(preIt != preloadedOverrides.end()) {
      sequences.emplace_back(ani, *preIt);
      seqPtr = &sequences.back();
      } else {
      seqPtr = &loadMAN(ani, std::string(name) + '-' + ani.name + ".MAN");
      }
    auto& data = *seqPtr;
    data.data->sfx = std::move(ani.sfx);
    data.data->gfx = std::move(ani.sfx_ground);
    data.data->events = std::move(ani.events);
    data.data->mmStartAni = std::move(ani.morph);

    data.data->pfx.resize(ani.pfx.size() + ani.pfx_stop.size());
    for(size_t i=0; i<ani.pfx.size(); ++i) {
      static_cast<asset::MdsParticleEffect&>(data.data->pfx[i]) = std::move(ani.pfx[i]);
      }
    for(size_t i=0; i<ani.pfx_stop.size(); ++i) {
      auto& pf = data.data->pfx[i + ani.pfx.size()];
      pf.index = ani.pfx_stop[i].index;
      pf.frame = ani.pfx_stop[i].frame;
      pf.pfxStop = true;
      }

    std::stable_sort(data.data->pfx.begin(), data.data->pfx.end(), [](const MdsParticleEffect& l, const MdsParticleEffect& r) {
      return l.frame < r.frame;
      });
    }

  for(auto& co : p.combinations) {
    string_frm cname(co.model, 1+(co.last_frame-1)/2);

    bool found=false;
    for(size_t r=0;r<sequences.size();++r) { // reverse search: expect to find animations right before aniComb
      auto& i = sequences[sequences.size()-r-1];
      if(i.askName==cname) {
        auto d = i.data;
        sequences.emplace_back();
        Animation::Sequence& ani = sequences.back();
        ani.name     = co.name;
        ani.askName  = co.model;
        ani.layer    = co.layer;
        ani.flags    = co.flags;
        ani.blendIn  = uint64_t(1000*co.blend_in);
        ani.blendOut = uint64_t(1000*co.blend_out);
        ani.next     = std::move(co.next);
        ani.data     = d; // set first as default
        ani.comb.resize(size_t(co.last_frame));
        found=true;
        break;
        }
      }

    if(!found) {
      Log::d("comb not found: ", co.name," -> ", co.model, "(", cname, ")"); // error
      }
    }

  mesh = std::move(p.meshes);
  meshDef = std::move(p.skeleton);

  setupIndex();
  }

Animation::Animation(asset::ModelScript& p, std::string_view, const std::vector<asset::ModelAnimation>& preloaded) {
  ref = std::move(p.aliases);
  for(auto& ani : p.animations) {
    auto found = std::find_if(preloaded.begin(), preloaded.end(), [&](const asset::ModelAnimation& m) {
      return m.name == ani.name;
      });
    if(found == preloaded.end())
      continue;
    sequences.emplace_back(ani, *found);
    auto& seq = sequences.back();
    seq.data->sfx = std::move(ani.sfx);
    seq.data->gfx = std::move(ani.sfx_ground);
    seq.data->events = std::move(ani.events);
    seq.data->mmStartAni = std::move(ani.morph);

    seq.data->pfx.resize(ani.pfx.size() + ani.pfx_stop.size());
    for(size_t i=0; i<ani.pfx.size(); ++i)
      static_cast<asset::MdsParticleEffect&>(seq.data->pfx[i]) = std::move(ani.pfx[i]);
    for(size_t i=0; i<ani.pfx_stop.size(); ++i) {
      auto& pf = seq.data->pfx[i + ani.pfx.size()];
      pf.index = ani.pfx_stop[i].index;
      pf.frame = ani.pfx_stop[i].frame;
      pf.pfxStop = true;
      }
    std::stable_sort(seq.data->pfx.begin(), seq.data->pfx.end(), [](const MdsParticleEffect& l, const MdsParticleEffect& r) {
      return l.frame < r.frame;
      });
    }
  mesh = std::move(p.meshes);
  meshDef = std::move(p.skeleton);
  setupIndex();
  }

const Animation::Sequence* Animation::sequence(std::string_view name) const {
  if(name.empty() || sequences.empty())
    return nullptr;
  if(!seqIndex.empty()) {
    const uint64_t h64  = keyedHash64(name, hashSeed);
    const uint32_t tag  = static_cast<uint32_t>(h64 >> 32);
    const size_t   mask = seqIndex.size() - 1;
    size_t         slot = static_cast<size_t>(h64) & mask;
    for(size_t probe = 0; probe < MaxHashProbe; ++probe) {
      const HashSlot s = seqIndex[slot];
      if(s.index == EmptyIndex)
        return nullptr;
      if(s.hash == tag && sequences[s.index].name == name)
        return &sequences[s.index];
      slot = (slot + 1) & mask;
      }
    }
  auto it = std::lower_bound(sequences.begin(), sequences.end(), name,
                             [](const Sequence& seq, std::string_view key) {
                               return seq.name < key;
                               });
  if(it != sequences.end() && it->name == name)
    return &(*it);
  return nullptr;
  }

const Animation::Sequence *Animation::sequenceAsc(std::string_view name) const {
  if(sequences.empty())
    return nullptr;
  if(!askIndex.empty()) {
    const uint64_t h64  = keyedHash64(name, hashSeed);
    const uint32_t tag  = static_cast<uint32_t>(h64 >> 32);
    const size_t   mask = askIndex.size() - 1;
    size_t         slot = static_cast<size_t>(h64) & mask;
    for(size_t probe = 0; probe < MaxHashProbe; ++probe) {
      const HashSlot s = askIndex[slot];
      if(s.index == EmptyIndex)
        return nullptr;
      if(s.hash == tag && sequences[s.index].askName == name)
        return &sequences[s.index];
      slot = (slot + 1) & mask;
      }
    }
  if(!askSorted.empty()) {
    auto it = std::lower_bound(askSorted.begin(), askSorted.end(), name,
                               [this](uint32_t idx, std::string_view key) {
                                 return sequences[idx].askName < key;
                                 });
    if(it != askSorted.end() && sequences[*it].askName == name)
      return &sequences[*it];
    return nullptr;
    }
  for(const auto& i : sequences)
    if(i.askName == name)
      return &i;
  return nullptr;
  }

std::string_view Animation::aliasTarget(std::string_view aliasName) const {
  if(aliasName.empty() || aliasTargets.empty())
    return {};

  auto lookup = [&](std::string_view key) -> std::string_view {
    auto it = std::lower_bound(aliasTargets.begin(), aliasTargets.end(), key,
                               [](const AliasEntry& entry, std::string_view k) {
                                 return entry.alias < k;
                               });
    if(it != aliasTargets.end() && it->alias == key)
      return it->target;
    return {};
    };

  if(aliasName.size() <= 256) {
    char upperBuf[256];
    for(size_t i = 0; i < aliasName.size(); ++i)
      upperBuf[i] = GothicText::asciiUpper(aliasName[i]);
    return lookup(std::string_view(upperBuf, aliasName.size()));
    }

  std::string upper(aliasName);
  for(auto& c : upper)
    c = GothicText::asciiUpper(c);
  return lookup(upper);
  }

void Animation::debug() const {
  for(auto& i:sequences)
    Log::d(i.name);
  }

std::string_view Animation::defaultMesh() const {
  if(!meshDef.name.empty() && !meshDef.disable_mesh)
    return meshDef.name;
  return "";
  }

Animation::Sequence& Animation::loadMAN(const asset::MdsAnimation& hdr, std::string_view name) {
  sequences.emplace_back(hdr,name);
  auto& ret = sequences.back();
  if(ret.data==nullptr) {
    ret.data = std::make_shared<AnimData>();
    Log::e("unable to load animation sequence: \"",name,"\"");
    }
  return ret;
  }

void Animation::buildHashIndices(uint64_t seed, size_t maxProbe) {
  hashSeed = seed;
  seqIndex.clear();
  askIndex.clear();
  askSorted.clear();
  if(sequences.empty())
    return;

  auto hasRunAtLeast = [maxProbe](const std::vector<HashSlot>& table) noexcept -> bool {
    const size_t cap = table.size();
    if(cap == 0)
      return false;
    if(maxProbe == 0)
      return true;
    size_t firstEmpty = cap;
    for(size_t i = 0; i < cap; ++i) {
      if(table[i].index == EmptyIndex) {
        firstEmpty = i;
        break;
        }
      }
    if(firstEmpty == cap)
      return cap >= maxProbe;
    const size_t mask = cap - 1;
    size_t       idx  = firstEmpty;
    size_t       run  = 0;
    for(size_t step = 0; step < cap; ++step) {
      idx = (idx + 1) & mask;
      if(table[idx].index != EmptyIndex) {
        ++run;
        if(run >= maxProbe)
          return true;
        } else {
        run = 0;
        }
      }
    return false;
    };

  const size_t n   = std::min<size_t>(sequences.size(), static_cast<size_t>(EmptyIndex));
  const size_t cap = hashTableCapacity(sequences.size());
  if(cap > 0 && maxProbe > 0) {
    const size_t mask = cap - 1;

    seqIndex.assign(cap, HashSlot{});
    bool seqOverflow = false;
    for(size_t i = 0; i < n && !seqOverflow; ++i) {
      const auto& sq = sequences[i];
      if(sq.name.empty())
        continue;
      const uint64_t h64    = keyedHash64(sq.name, seed);
      const uint32_t tag    = static_cast<uint32_t>(h64 >> 32);
      size_t         slot   = static_cast<size_t>(h64) & mask;
      bool           placed = false;
      for(size_t probe = 0; probe < maxProbe; ++probe) {
        if(seqIndex[slot].index == EmptyIndex) {
          seqIndex[slot].hash  = tag;
          seqIndex[slot].index = static_cast<uint32_t>(i);
          placed = true;
          break;
          }
        if(seqIndex[slot].hash == tag && sequences[seqIndex[slot].index].name == sq.name) {
          placed = true;
          break;
          }
        slot = (slot + 1) & mask;
        }
      if(!placed)
        seqOverflow = true;
      }
    if(seqOverflow || hasRunAtLeast(seqIndex))
      std::vector<HashSlot>().swap(seqIndex);

    askIndex.assign(cap, HashSlot{});
    bool askOverflow = false;
    for(size_t i = 0; i < n && !askOverflow; ++i) {
      const auto&    sq     = sequences[i];
      const uint64_t h64    = keyedHash64(sq.askName, seed);
      const uint32_t tag    = static_cast<uint32_t>(h64 >> 32);
      size_t         slot   = static_cast<size_t>(h64) & mask;
      bool           placed = false;
      for(size_t probe = 0; probe < maxProbe; ++probe) {
        if(askIndex[slot].index == EmptyIndex) {
          askIndex[slot].hash  = tag;
          askIndex[slot].index = static_cast<uint32_t>(i);
          placed = true;
          break;
          }
        if(askIndex[slot].hash == tag && sequences[askIndex[slot].index].askName == sq.askName) {
          placed = true;
          break;
          }
        slot = (slot + 1) & mask;
        }
      if(!placed)
        askOverflow = true;
      }
    if(askOverflow || hasRunAtLeast(askIndex))
      std::vector<HashSlot>().swap(askIndex);
    }

  if(askIndex.empty()) {
    askSorted.resize(n);
    for(size_t i = 0; i < n; ++i)
      askSorted[i] = static_cast<uint32_t>(i);
    std::sort(askSorted.begin(), askSorted.end(), [this](uint32_t a, uint32_t b) {
      const auto& sa = sequences[a].askName;
      const auto& sb = sequences[b].askName;
      if(sa != sb)
        return sa < sb;
      return a < b;
      });
    size_t out = 0;
    for(size_t i = 0; i < askSorted.size(); ++i) {
      if(out > 0 && sequences[askSorted[out - 1]].askName == sequences[askSorted[i]].askName)
        continue;
      askSorted[out++] = askSorted[i];
      }
    askSorted.resize(out);
    }
  }

void Animation::setupIndex() {
  aliasTargets.clear();
  seqIndex.clear();
  askIndex.clear();
  askSorted.clear();
  for(auto& sq:sequences)
    sq.data->setupEvents(sq.data->fpsRate);

  for(auto& r:ref) {
    Sequence ani;
    std::string targetName;
    for(auto& s:sequences)
      if(s.askName==r.alias) {
        ani.data = s.data;
        targetName = !s.name.empty() ? s.name : s.askName;
        }

    if(ani.data==nullptr) {
      Log::d("alias not found: ",r.name," -> ",r.alias);
      continue;
      }

    ani.name     = r.name;
    ani.layer    = r.layer;
    ani.flags    = r.flags;
    ani.blendIn  = uint64_t(1000 * r.blend_in);
    ani.blendOut = uint64_t(1000 * r.blend_out);
    ani.reverse  = r.direction != asset::AnimationDirection::FORWARD;
    ani.next     = r.next;
    if(!targetName.empty()) {
      std::string upperAlias = r.name;
      for(auto& c:upperAlias)
        c = GothicText::asciiUpper(c);
      std::string upperTarget = targetName;
      for(auto& c:upperTarget)
        c = GothicText::asciiUpper(c);
      aliasTargets.push_back(AliasEntry{std::move(upperAlias), std::move(upperTarget)});
      }
    sequences.emplace_back(std::move(ani));
    }
  ref.clear();

  if(!aliasTargets.empty()) {
    std::stable_sort(aliasTargets.begin(), aliasTargets.end(),
                     [](const AliasEntry& a, const AliasEntry& b) {
                       return a.alias < b.alias;
                     });
    size_t out = 0;
    for(size_t i = 0; i < aliasTargets.size(); ++i) {
      if(i + 1 < aliasTargets.size() && aliasTargets[i].alias == aliasTargets[i + 1].alias)
        continue;
      if(out != i)
        aliasTargets[out] = std::move(aliasTargets[i]);
      ++out;
      }
    aliasTargets.resize(out);
    }

  for(auto& sq:sequences) {
    for(auto& i:sq.name)
      i = GothicText::asciiUpper(i);
    for(auto& i:sq.next)
      i = GothicText::asciiUpper(i);
    }

  // the reload from the quiver (own content, JIVAT_QUIVERRELOAD): its clip plays as T_BOWRELOAD, so the tempo,
  // the solver and every check of the reload stay as they are; off, G2's
  if(BowDraw::isQuiverReload()) {
    auto own = std::find_if(sequences.begin(),sequences.end(),[](const Sequence& s){ return s.name==BowDraw::QuiverReloadAnim; });
    if(own!=sequences.end()) {
      sequences.erase(std::remove_if(sequences.begin(),sequences.end(),[](const Sequence& s){
        return s.name==BowDraw::ReloadAnim;
        }),sequences.end());
      own = std::find_if(sequences.begin(),sequences.end(),[](const Sequence& s){ return s.name==BowDraw::QuiverReloadAnim; });
      own->name      = BowDraw::ReloadAnim;
      own->ownReload = true;
      }
    }

  std::sort(sequences.begin(),sequences.end(),[](const Sequence& a,const Sequence& b){
    return a.name<b.name;
    });

  hashSeed = generateHashSeed(this);
  buildHashIndices(hashSeed, MaxHashProbe);

  for(auto& s:sequences) {
    if(s.comb.size()==0)
      continue;
    for(size_t i=0;i<s.comb.size();++i) {
      string_frm name(s.askName, int(i+1));
      s.comb[i] = sequenceAsc(name);
      }
    }

  for(auto& i:sequences) {
    if((i.next==i.askName && !i.next.empty()) || i.next==i.name)
      i.animCls = Loop;
    if(!i.data->defWindow.empty()) {
      i.animCls = Transition;
      i.next    = "";
      }

    if(i.name.find("S_")==0)
      i.shortName = &i.name[2];
    if(i.name=="T_1HRUN_2_1H"   || i.name=="T_BOWRUN_2_BOW" ||
       i.name=="T_2HRUN_2_2H"   || i.name=="T_CBOWRUN_2_CBOW" ||
       i.name=="T_MAGRUN_2_MAG" || i.name=="T_FISTRUN_2_FIST")
      i.next = "";
    i.reloadAnim   = BowDraw::isReloadAnim(i.name);
    i.standingAnim = i.isIdle() ||
                     i.name=="S_FISTRUN"  || i.name=="S_MAGRUN"  ||
                     i.name=="S_1HRUN"    || i.name=="S_BOWRUN"  ||
                     i.name=="S_2HRUN"    || i.name=="S_CBOWRUN" ||
                     i.name=="S_RUN"      || i.name=="S_WALK"    ||
                     i.name=="S_FISTWALK" || i.name=="S_MAGWALK" ||
                     i.name=="S_1HWALK"   || i.name=="S_BOWWALK" ||
                     i.name=="S_2HWALK"   || i.name=="S_CBOWWALK";
    i.attackAnim = i.isAttackAnim() ? 1 : 0;
    }

  for(auto& i:sequences) {
    i.nextPtr = sequence(i.next);
    i.owner   = this;
    }
  // for(auto& i:sequences)
  //   Log::i(i.name);
  }


void Animation::Sequence::setupHeader(const asset::MdsAnimation& hdr) {
  data = std::make_shared<AnimData>();
  askName    = hdr.name;
  layer      = hdr.layer;
  flags      = hdr.flags;
  blendIn    = uint64_t(1000*hdr.blend_in);
  blendOut   = uint64_t(1000*hdr.blend_out);
  next       = hdr.next;
  reverse    = hdr.direction != asset::AnimationDirection::FORWARD;

  data->firstFrame = uint32_t(hdr.first_frame);
  data->lastFrame  = uint32_t(hdr.last_frame);
  }

Animation::Sequence::Sequence(const asset::MdsAnimation& hdr, std::string_view fname) {
  std::shared_ptr<ClipCache> cache;
  if(const auto* clip=Resources::animationClip(fname,cache)) {
    setupHeader(hdr);
    name            = clip->name;
    layer           = clip->layer;
    data->fpsRate   = clip->fps;
    data->numFrames = clip->frameCount;
    data->nodeIndex = clip->nodeIndex;
    data->clip      = clip;
    data->cache     = std::move(cache);
    } else {
    asset::ModelAnimation p;
    if(!Resources::loadAnimationData(fname,p))
      return;
    setupHeader(hdr);
    name            = std::move(p.name);
    layer           = p.layer;
    data->fpsRate   = p.fps;
    data->numFrames = p.frame_count;
    data->nodeIndex = std::move(p.node_indices);
    data->samples   = std::move(p.samples);
    }
  data->setupMoveTr();
  data->sparse = AnimSample::sparse(data->fpsRate,data->numFrames);
  }

Animation::Sequence::Sequence(const asset::MdsAnimation& hdr, const asset::ModelAnimation& p) {
  setupHeader(hdr);
  name  = p.name;
  layer = p.layer;

  data->fpsRate   = p.fps;
  data->numFrames = p.frame_count;
  data->nodeIndex = p.node_indices;
  data->samples   = p.samples;

  data->setupMoveTr();
  data->sparse = AnimSample::sparse(data->fpsRate,data->numFrames);
  }

const Animation::AnimData& Animation::Sequence::timingData(bool preferXsoma) const {
  return (preferXsoma && xsoma != nullptr) ? xsoma->timing : *data;
  }

bool Animation::Sequence::isFinished(uint64_t now, uint64_t sTime, uint16_t comboLen, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  const uint64_t t = now-sTime;
  if(comboLen<d.defHitEnd.size()) {
    if(t>d.defHitEnd[comboLen])
      return true;
    }
  return float(t)>totalTime(preferXsoma);
  }

float Animation::Sequence::totalTime(bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  if(d.fpsRate<=0.f)
    return 0.f;
  return float(d.numFrames)*1000.f/d.fpsRate;
  }

float Animation::Sequence::atkTotalTime(uint16_t comboLen, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  if(comboLen<d.defHitEnd.size()) {
    uint64_t time = d.defHitEnd[comboLen];
    return float(time);
    }
  return totalTime(preferXsoma);
  }

bool Animation::Sequence::canInterrupt(uint64_t now, uint64_t sTime, uint16_t comboLen, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  const bool isLoop = (preferXsoma && xsoma != nullptr) ? xsoma->loop : (animCls == Animation::Loop);
  const uint16_t cId = uint16_t(comboLen*2u);
  if(!isLoop && (animCls==Animation::Transition || (preferXsoma && xsoma != nullptr))) {
    if(size_t(cId+1)<d.defWindow.size() && d.defWindow.size()>0 && !d.defHitEnd.empty()) {
      return !((now-sTime)<=d.defWindow[cId+0]);
      }
    if(isSettle() && StopFoot::enabled()) {
      // a stop of our own: the body has come to rest, the rest of the clip only straightens it up
      const uint64_t frame = uint64_t(float(now-sTime)*d.fpsRate/1000.f);
      return frame>=d.restFrame;
      }
    return false;
    }

  if(size_t(cId+1)<d.defWindow.size() && isInComboWindow(now-sTime,comboLen,preferXsoma)) {
    return false;
    }
  return true;
  }

bool Animation::Sequence::isInComboWindow(uint64_t t, uint16_t comboLen, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  uint16_t id = uint16_t(comboLen*2u);
  if(size_t(id+1)>=d.defWindow.size())
    return false;
  return (d.defWindow[id+0]<t && t<=d.defWindow[id+1]);
  }

bool Animation::Sequence::isDefParWindow(uint64_t t, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  if(d.defParFrame.size()!=2)
    return false;
  return d.defParFrame[0]<=t && t<d.defParFrame[1];
  }

bool Animation::Sequence::isDefWindow(uint64_t t, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  for(size_t i=0;i+1<d.defWindow.size();i+=2) {
    if(d.defWindow[i+0]<=t && t<d.defWindow[i+1])
      return true;
    }
  return false;
  }

bool Animation::Sequence::computeAttackAnim() const {
  if(data==nullptr)
    return false;
  for(const auto& e:data->events)
    if(e.type==asset::MdsEventType::OPTIMAL_FRAME)
      return true;
  return false;
  }

bool Animation::Sequence::isPrehit(uint64_t sTime, uint64_t now, bool preferXsoma) const {
  auto& d         = timingData(preferXsoma);
  auto  numFrames = d.numFrames;
  if(numFrames==0)
    return false;

  int64_t frame = int64_t(float(now-sTime)*d.fpsRate/1000.f);

  for(auto& e:d.events)
    if(e.type == asset::MdsEventType::OPTIMAL_FRAME)
      for(auto i : e.frames)
        if(int64_t(i) > frame)
          return true;
  return false;
  }

bool Animation::Sequence::extractFrames(uint64_t& frameA,uint64_t& frameB,bool& invert,uint64_t barrier, uint64_t sTime, uint64_t now, bool preferXsoma) const {
  auto& d         = timingData(preferXsoma);
  auto  numFrames = d.numFrames;
  if(numFrames==0 || d.fpsRate<=0.f)
    return false;

  float fpsRate = d.fpsRate;
  frameA  = uint64_t(float(barrier-sTime)*fpsRate/1000.f);
  frameB  = uint64_t(float(now    -sTime)*fpsRate/1000.f);

  if(frameA==frameB)
    return false;

  const bool isLoop = (preferXsoma && xsoma != nullptr) ? xsoma->loop : (animCls == Animation::Loop);
  const uint64_t count = isLoop ? d.loopFrames() : numFrames;
  if(count==0)
    return false;
  if(isLoop){
    frameA%=count;
    frameB%=count;
    } else {
    frameA = std::min<uint64_t>(frameA,numFrames);
    frameB = std::min<uint64_t>(frameB,numFrames);
    }

  if(reverse) {
    frameA = count-frameA;
    frameB = count-frameB;
    std::swap(frameA,frameB);
    }

  invert = (frameB<frameA);
  if(invert)
    std::swap(frameA,frameB);
  return true;
  }

void Animation::Sequence::processSfx(uint64_t barrier, uint64_t sTime, uint64_t now, AnimationGroundSound* npc, AnimationSound* mob, bool preferXsoma) const {
  uint64_t frameA=0,frameB=0;
  bool     invert=false;
  if(!extractFrames(frameA,frameB,invert,barrier,sTime,now,preferXsoma))
    return;

  auto& d = timingData(preferXsoma);
  for(auto& i:d.sfx) {
    uint64_t fr = frameClamp(i.frame,d.firstFrame,d.numFrames,d.lastFrame);
    if(((frameA<=fr && fr<frameB) ^ invert) || i.frame==int32_t(d.lastFrame)) {
      if(npc!=nullptr)
        npc->emitSoundEffect(i.name,i.range,i.empty_slot);
      if(mob!=nullptr)
        mob->emitSoundEffect(i.name,i.range,i.empty_slot);
      }
    }
  if(npc!=nullptr && !npc->isInAir()) {
    for(auto& i:d.gfx){
      uint64_t fr = frameClamp(i.frame,d.firstFrame,d.numFrames,d.lastFrame);
      if((frameA<=fr && fr<frameB) ^ invert)
        npc->emitSoundGround(i.name, i.range, i.empty_slot);
      }
    }
  }

void Animation::Sequence::processPfx(uint64_t barrier, uint64_t sTime, uint64_t now, AnimationPfx& world, bool preferXsoma) const {
  auto& d = timingData(preferXsoma);
  if(d.pfx.empty())
    return;

  uint64_t frameA=0,frameB=0;
  bool     invert=false;
  if(!extractFrames(frameA,frameB,invert,barrier,sTime,now,preferXsoma))
    return;

  if(invert) {
    //NOTE: carefull with ordering, in new loop:
    //  first finish event of current frame, then start events of the next one
    for(auto& i:d.pfx) {
      uint64_t fr = frameClamp(i.frame,d.firstFrame,d.numFrames,d.lastFrame);
      if(!(fr<frameB))
        processPfx(i, world);
      }
    for(auto& i:d.pfx) {
      uint64_t fr = frameClamp(i.frame,d.firstFrame,d.numFrames,d.lastFrame);
      if(!(frameA<=fr))
        processPfx(i, world);
      }
    } else {
    for(auto& i:d.pfx) {
      uint64_t fr = frameClamp(i.frame,d.firstFrame,d.numFrames,d.lastFrame);
      if(frameA<=fr && fr<frameB)
        processPfx(i, world);
      }
    }
  }

void Animation::Sequence::processPfx(const MdsParticleEffect& p, AnimationPfx& world) const {
  world.animationPfx(p);
  }

Animation::LogicEvent Animation::Sequence::logicEvent(LogicEvent::Kind kind, size_t index, uint64_t frame, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  LogicEvent event;
  event.kind = kind;
  event.frame = frame;
  event.index = index;
  // extractFrames delivers forward events after their frame enters the
  // half-open interval; reverse playback reaches that boundary from above.
  const auto playedFrame = reverse ? uint64_t(d.numFrames)-frame : frame+1;
  event.time = uint64_t(std::ceil(double(playedFrame)*1000.0/double(d.fpsRate)));
  event.delivered = kind==LogicEvent::Tag || kind==LogicEvent::Ground || kind==LogicEvent::Morph;
  if(kind==LogicEvent::Tag) {
    const auto& tag = d.events[index];
    event.def = tag.type;
    event.item = tag.item;
    event.slot[0] = tag.slot;
    event.slot[1] = tag.slot2;
    }
  else if(kind==LogicEvent::Morph) {
    event.item = d.mmStartAni[index].animation;
    event.slot[0] = d.mmStartAni[index].node;
    }
  else if(kind==LogicEvent::Ground) {
    event.item = d.gfx[index].name;
    }
  else if(kind==LogicEvent::Sound) {
    event.item = d.sfx[index].name;
    }
  else if(kind==LogicEvent::Particle) {
    event.item = d.pfx[index].name;
    event.slot[0] = d.pfx[index].position;
    }
  return event;
  }

Animation::LogicEvent Animation::Sequence::logicTag(size_t index, bool preferXsoma) const {
  const auto& d = timingData(preferXsoma);
  return logicEvent(LogicEvent::Tag,index,frameClamp(d.events[index].frame,d.firstFrame,d.numFrames,d.lastFrame),preferXsoma);
  }

void Animation::Sequence::logicEvents(std::vector<LogicEvent>& out, bool preferXsoma) const {
  out.clear();
  if(data==nullptr && !(preferXsoma && xsoma!=nullptr))
    return;
  const auto& d = timingData(preferXsoma);
  if(d.numFrames==0 || d.fpsRate<=0.f)
    return;
  auto append = [&](LogicEvent::Kind kind, size_t index, int32_t frame) {
    out.push_back(logicEvent(kind,index,frameClamp(frame,d.firstFrame,d.numFrames,d.lastFrame),preferXsoma));
    };
  for(size_t i=0; i<d.events.size(); ++i) {
    const auto& tag = d.events[i];
    if(tag.type==asset::MdsEventType::OPTIMAL_FRAME) {
      for(auto frame:tag.frames)
        out.push_back(logicEvent(LogicEvent::Tag,i,d.optimalFrame(frame),preferXsoma));
      } else {
      append(LogicEvent::Tag,i,tag.frame);
      }
    }
  for(size_t i=0; i<d.gfx.size(); ++i)
    append(LogicEvent::Ground,i,d.gfx[i].frame);
  for(size_t i=0; i<d.mmStartAni.size(); ++i)
    append(LogicEvent::Morph,i,d.mmStartAni[i].frame);
  for(size_t i=0; i<d.sfx.size(); ++i)
    append(LogicEvent::Sound,i,d.sfx[i].frame);
  for(size_t i=0; i<d.pfx.size(); ++i)
    append(LogicEvent::Particle,i,d.pfx[i].frame);
  auto boundaries = [&](LogicEvent::Kind kind, asset::MdsEventType def, const std::vector<uint64_t>& times) {
    for(size_t i=0; i<times.size(); ++i) {
      LogicEvent event;
      event.kind = kind;
      event.def = def;
      event.index = i;
      // The combat queries use these times directly, including on reverse
      // sequences; they do not use extractFrames' reversed event interval.
      event.time = times[i];
      out.push_back(event);
      }
    };
  boundaries(LogicEvent::HitEnd,asset::MdsEventType::HIT_END,d.defHitEnd);
  boundaries(LogicEvent::ParFrame,asset::MdsEventType::PARRY_FRAME,d.defParFrame);
  boundaries(LogicEvent::Window,asset::MdsEventType::COMBO_WINDOW,d.defWindow);
  std::stable_sort(out.begin(),out.end(),[](const LogicEvent& a,const LogicEvent& b) {
    return a.time<b.time;
    });
  }

void Animation::Sequence::processEvents(uint64_t barrier, uint64_t sTime, uint64_t now, EvCount& ev,
                                        const LogicEventObserver* observer, bool preferXsoma) const {
  uint64_t frameA=0,frameB=0;
  bool     invert=false;
  if(!extractFrames(frameA,frameB,invert,barrier,sTime,now,preferXsoma))
    return;

  auto& d       = timingData(preferXsoma);
  float fpsRate = d.fpsRate;

  for(size_t index=0; index<d.events.size(); ++index) {
    const auto& e = d.events[index];
    if(e.type == asset::MdsEventType::OPTIMAL_FRAME) {
      for(auto i:e.frames) {
        uint64_t fr = d.optimalFrame(i);
        if((frameA<=fr && fr<frameB) ^ invert) {
          processEvent(e,ev,uint64_t(float(fr)*1000.f/fpsRate)+sTime);
          if(observer!=nullptr && observer->fired!=nullptr)
            observer->fired(observer->context,logicEvent(LogicEvent::Tag,index,fr,preferXsoma));
          }
        }
      } else {
      uint64_t fr = frameClamp(e.frame,d.firstFrame,d.numFrames,d.lastFrame);
      if((frameA<=fr && fr<frameB) ^ invert) {
        processEvent(e,ev,uint64_t(float(fr)*1000.f/fpsRate)+sTime);
        if(observer!=nullptr && observer->fired!=nullptr)
          observer->fired(observer->context,logicEvent(LogicEvent::Tag,index,fr,preferXsoma));
        }
      }
    }

  for(size_t index=0; index<d.gfx.size(); ++index) {
    const auto& i = d.gfx[index];
    uint64_t fr = frameClamp(i.frame,d.firstFrame,d.numFrames,d.lastFrame);
    if((frameA<=fr && fr<frameB) ^ invert) {
      ev.groundSounds++;
      if(observer!=nullptr && observer->fired!=nullptr)
        observer->fired(observer->context,logicEvent(LogicEvent::Ground,index,fr,preferXsoma));
      }
    }

  for(size_t index=0; index<d.mmStartAni.size(); ++index) {
    const auto& i = d.mmStartAni[index];
    uint64_t fr = frameClamp(i.frame,d.firstFrame,d.numFrames,d.lastFrame);
    if((frameA<=fr && fr<frameB) ^ invert) {
      EvMorph e;
      e.anim = i.animation;
      e.node = i.node;
      ev.morph.push_back(e);
      if(observer!=nullptr && observer->fired!=nullptr)
        observer->fired(observer->context,logicEvent(LogicEvent::Morph,index,fr,preferXsoma));
      }
    }
  }

void Animation::Sequence::processEvent(const asset::MdsEventTag& e, Animation::EvCount &ev, uint64_t time) {
  switch(e.type) {
    case asset::MdsEventType::OPTIMAL_FRAME:
      ev.def_opt_frame++;
      break;
    case asset::MdsEventType::SET_FIGHT_MODE:
      ev.weaponCh = e.fight_mode;
      break;
    case asset::MdsEventType::ITEM_CREATE:
    case asset::MdsEventType::ITEM_EXCHANGE:{
      EvTimed ex;
      ex.def     = e.type;
      ex.item    = e.item;
      ex.slot[0] = e.slot;
      ex.time    = time;
      ev.timed.push_back(ex);
      break;
      }
    case asset::MdsEventType::ITEM_INSERT:
    case asset::MdsEventType::ITEM_REMOVE:
    case asset::MdsEventType::ITEM_DESTROY:
    case asset::MdsEventType::ITEM_PLACE: {
      EvTimed ex;
      ex.def     = e.type;
      ex.slot[0] = e.slot;
      ex.time    = time;
      ev.timed.push_back(ex);
      break;
      }
    case asset::MdsEventType::MUNITION_PLACE:
    case asset::MdsEventType::MUNITION_REMOVE: {
      EvTimed ex;
      ex.def     = e.type;
      ex.slot[0] = e.slot;
      ex.time    = time;
      ev.timed.push_back(ex);
      break;
      }
    case asset::MdsEventType::MESH_SWAP: {
      EvTimed ex;
      ex.def     = e.type;
      ex.slot[0] = e.slot;
      ex.slot[1] = e.slot2;
      ex.time    = time;
      ev.timed.push_back(ex);
      break;
      }
    case asset::MdsEventType::TORCH_DRAW:
    case asset::MdsEventType::TORCH_INVENTORY:
    case asset::MdsEventType::TORCH_DROP: {
      EvTimed ex;
      ex.def     = e.type;
      ex.slot[0] = e.slot;
      ex.time    = time;
      ev.timed.push_back(ex);
      break;
      }
    default:
      break;
    }
  }

Tempest::Vec3 Animation::Sequence::speed(uint64_t at, uint64_t dt, bool preferXsoma) const {
  auto a = translateXZ(at, preferXsoma), b=translateXZ(at+dt, preferXsoma); // note: at-dt vs at is more correct probably
  Tempest::Vec3 f = b-a;

  if(reverse)
    return -f;
  return f;
  }

Tempest::Vec3 Animation::Sequence::translateXZ(uint64_t at, bool preferXsoma) const {
  auto&    d         = timingData(preferXsoma);
  uint32_t numFrames = d.numFrames;
  if(numFrames==0 || d.tr.size()==0)
    return Tempest::Vec3();

  const bool isLoop = (preferXsoma && xsoma != nullptr) ? xsoma->loop : (animCls == Animation::Loop);
  if(!isLoop && (animCls==Transition || (preferXsoma && xsoma != nullptr)) && !isFly()){
    uint64_t all=uint64_t(totalTime(preferXsoma));
    if(TransEnd::enabled())
      all += uint64_t(1000.f/d.fpsRate); // the game frame that crosses the clip's end goes on at the end's speed
    if(at>all)
      at = all;
    }

  float    fr     = float(d.fpsRate*float(at))/1000.f;
  float    over   = 0;
  if(!isLoop && (animCls==Transition || (preferXsoma && xsoma != nullptr)) && !isFly() && TransEnd::enabled() && TransEnd::past(fr,d.tr.size(),over)) {
    // past the last sample the root has no step of its own: the body keeps the speed it ended with
    const Tempest::Vec3 prev = d.tr.size()>1 ? d.tr.back() : Tempest::Vec3();
    return Tempest::Vec3(TransEnd::extend(d.moveTr.x,prev.x,over),
                         TransEnd::extend(d.moveTr.y,prev.y,over),
                         TransEnd::extend(d.moveTr.z,prev.z,over));
    }
  float    a      = std::fmod(fr,1.f);
  uint64_t frameA = uint64_t(fr);
  uint64_t frameB = frameA+1;

  auto  mA = frameA/d.tr.size();
  auto  pA = d.tr[size_t(frameA%d.tr.size())];

  auto  mB = frameB/d.tr.size();
  auto  pB = d.tr[size_t(frameB%d.tr.size())];

  pA += d.moveTr*float(mA);
  pB += d.moveTr*float(mB);

  Tempest::Vec3 p = pA + (pB-pA)*a;
  return p;
  }

void Animation::Sequence::schemeName(char scheme[64]) const {
  scheme[0] = '\0';
  for(size_t i=0, r=0; i<name.size(); ++i) {
    if(name[i]=='_') {
      for(i++;i<name.size() && r<63;++i) {
        if(name[i]=='_')
          break;
        scheme[r] = name[i];
        ++r;
        }
      scheme[r] = '\0';
      break;
      }
    }
  }

Animation::SampleLease Animation::AnimData::acquire() const {
  if(!streamed()) return {{},samples,true};
  auto owner=cache->acquire(*clip);
  if(!owner) return {};
  const std::span<const asset::AnimationSample> view=*owner;
  return {std::move(owner),view,true};
  }

void Animation::AnimData::prefetch() const {
  if(streamed()) cache->acquire(*clip);
  }

bool Animation::AnimData::failed() const {
  return streamed() && cache->failed(*clip);
  }

bool Animation::AnimData::budgetBlocked() const {
  return streamed() && cache->budgetBlocked(*clip);
  }

void Animation::AnimData::setupMoveTr() {
  const size_t sz=nodeIndex.size();
  if(sz==0 || nodeIndex[0]!=0) return;
  const size_t count=clip ? clip->roots.size() : samples.size()/sz;
  if(count==0) return;
  const auto root=[&](size_t frame) -> const asset::Vec3& {
    return clip ? clip->roots[frame] : samples[frame*sz].position;
    };
  const auto& a=root(0);
  const auto& b=root(count-1);
  translate={a.x,a.y,a.z};
  moveTr={b.x-a.x,b.y-a.y,b.z-a.z};
  tr.resize(count-1);
  std::vector<std::array<float,2>> way(tr.size());
  for(size_t i=0;i<tr.size();++i) {
    const auto& p=root(i);
    tr[i]={p.x-a.x,p.y-a.y,p.z-a.z};
    way[i]={tr[i].x,tr[i].z};
    constexpr float eps=0.4f;
    if(std::fabs(tr[i].x)>=eps || std::fabs(tr[i].y)>=eps || std::fabs(tr[i].z)>=eps)
      hasMoveTr=true;
    }
  restFrame=StopFoot::restFrame(way,moveTr.x,moveTr.z,fpsRate);
  }

uint32_t Animation::AnimData::loopFrames() const {
  static const float minTravel = 1.f; // cm over a cycle, along the ground
  if(numFrames<2 || tr.empty())
    return numFrames;
  if(moveTr.x*moveTr.x+moveTr.z*moveTr.z<minTravel*minTravel)
    return numFrames;
  return numFrames-1;
  }

uint32_t Animation::AnimData::optimalFrame(int32_t frame) const {
  // A side swing cut from the middle of a shared ASC counts its fight tags from its own first frame, as the
  // hit end and the combo window are read: t_1hAttackR is frames 21..40 of the file whose 1..19 are
  // t_1hAttackL and carries L's tags. A tag before the first frame is such a count; read as a frame of the
  // file it clamped to 0, and the blow fell at the start of the backswing.
  if(frame<int32_t(firstFrame))
    frame += int32_t(firstFrame)-1;
  return uint32_t(frameClamp(frame,firstFrame,numFrames,lastFrame));
  }

void Animation::AnimData::setupEvents(float fpsRate) {
  if(fpsRate<=0.f)
    return;

  int hasOptFrame = std::numeric_limits<int>::max();
  for(size_t i=0; i<events.size(); ++i)
    if(events[i].type==asset::MdsEventType::OPTIMAL_FRAME && !events[i].frames.empty()) {
      hasOptFrame = std::min(hasOptFrame, events[i].frames[0]);
      }

  for(size_t i=0; i<events.size(); ) {
    if(events[i].type==asset::MdsEventType::OPTIMAL_FRAME &&
       (events[i].frames.empty() || events[i].frames[0]!=hasOptFrame)) {
      events[i] = std::move(events.back());
      events.pop_back();
      } else {
      ++i;
      }
    }

  for(auto& r:events) {
    if(r.type==asset::MdsEventType::HIT_END)
      setupTime(defHitEnd,r.frames,fpsRate);
    if(r.type==asset::MdsEventType::PARRY_FRAME)
      setupTime(defParFrame,r.frames,fpsRate);
    if(r.type==asset::MdsEventType::COMBO_WINDOW)
      setupTime(defWindow,r.frames,fpsRate);
    }
  }


size_t Animation::probeCpuBytes() const {
  size_t bytes = sizeof(*this) +
                 sequences.capacity() * sizeof(Sequence) +
                 seqIndex.capacity() * sizeof(HashSlot) +
                 askIndex.capacity() * sizeof(HashSlot) +
                 askSorted.capacity() * sizeof(uint32_t) +
                 ref.capacity() * sizeof(ref[0]) +
                 aliasTargets.capacity() * sizeof(AliasEntry) +
                 mesh.capacity() * sizeof(mesh[0]) +
                 stringHeapBytes(meshDef.name);
  for(const auto& m : mesh)
    bytes += stringHeapBytes(m);
  for(const auto& ae : aliasTargets)
    bytes += stringHeapBytes(ae.alias) + stringHeapBytes(ae.target);
  std::unordered_set<const AnimData*> seen;
  std::unordered_set<const XsomaClipData*> seenXsoma;
  for(const auto& sq:sequences) {
    bytes += sq.comb.capacity() * sizeof(sq.comb[0]) +
             stringHeapBytes(sq.name) +
             stringHeapBytes(sq.askName) +
             stringHeapBytes(sq.stemKey) +
             stringHeapBytes(sq.next);
    if(sq.xsoma && seenXsoma.insert(sq.xsoma.get()).second) {
      const auto& x = *sq.xsoma;
      bytes += sizeof(x) + x.xsomaNodeIndex.capacity()*sizeof(x.xsomaNodeIndex[0]) +
               x.xsomaSamples.capacity()*sizeof(x.xsomaSamples[0]) +
               x.timing.tr.capacity()*sizeof(x.timing.tr[0]);
      }
    if(!sq.data || !seen.insert(sq.data.get()).second) continue;
    const auto& d=*sq.data;
    bytes+=sizeof(d)+d.samples.capacity()*sizeof(d.samples[0])+d.nodeIndex.capacity()*sizeof(d.nodeIndex[0])+
           d.tr.capacity()*sizeof(d.tr[0])+d.gfx.capacity()*sizeof(d.gfx[0])+d.sfx.capacity()*sizeof(d.sfx[0])+
           d.pfx.capacity()*sizeof(d.pfx[0])+d.tag.capacity()*sizeof(d.tag[0])+d.events.capacity()*sizeof(d.events[0])+
           d.mmStartAni.capacity()*sizeof(d.mmStartAni[0])+d.defHitEnd.capacity()*sizeof(d.defHitEnd[0])+
           d.defParFrame.capacity()*sizeof(d.defParFrame[0])+d.defWindow.capacity()*sizeof(d.defWindow[0]);
    }
  return bytes;
  }
