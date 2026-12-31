#include <algorithm>
#include <cstdlib>
#include "soundfx.h"
#include "gameservices.h"
#include "frameprofile.h"
#include "loadprobe.h"
#include "utils/ascii.h"

#include <Tempest/Log>
#include <Tempest/SoundDevice>

#include "resources.h"
#include "utils/string_frm.h"

bool SoundFx::soundLogEnabled() {
  static const bool enabled = std::getenv("JIVAT_SOUND_LOG")!=nullptr;
  return enabled;
  }

SoundFx::Cache::Cache(size_t budget) : budget(budget) {
  (void)SoundFx::soundLogEnabled();
  }

SoundFx::Cache::~Cache() {
  if(LoadProbe::enabled())
    Tempest::Log::i("[sound-cache] bytes=",bytes," peak=",peak," entries=",files.size(),
                    " hits=",hits," evictions=",evictions," bypasses=",bypasses);
  }

uint32_t SoundFx::Cache::allocateSlot() {
  if(freeHead!=kInvalidSlot) {
    const uint32_t idx = freeHead;
    freeHead = slots[idx].next;
    slots[idx].prev = kInvalidSlot;
    slots[idx].next = kInvalidSlot;
    return idx;
    }
  const uint32_t idx = uint32_t(slots.size());
  slots.emplace_back();
  return idx;
  }

void SoundFx::Cache::pushFront(uint32_t idx) noexcept {
  auto& s = slots[idx];
  s.prev = kInvalidSlot;
  s.next = head;
  if(head!=kInvalidSlot)
    slots[head].prev = idx;
  else
    tail = idx;
  head = idx;
  }

void SoundFx::Cache::moveToFront(uint32_t idx) noexcept {
  if(head==idx)
    return;
  auto& s = slots[idx];
  if(s.prev!=kInvalidSlot)
    slots[s.prev].next = s.next;
  if(s.next!=kInvalidSlot)
    slots[s.next].prev = s.prev;
  else
    tail = s.prev;
  s.prev = kInvalidSlot;
  s.next = head;
  if(head!=kInvalidSlot)
    slots[head].prev = idx;
  else
    tail = idx;
  head = idx;
  }

uint32_t SoundFx::Cache::popBack() noexcept {
  if(tail==kInvalidSlot)
    return kInvalidSlot;
  const uint32_t idx = tail;
  auto& s = slots[idx];
  tail = s.prev;
  if(tail!=kInvalidSlot)
    slots[tail].next = kInvalidSlot;
  else
    head = kInvalidSlot;
  s.prev = kInvalidSlot;
  s.next = kInvalidSlot;
  return idx;
  }

SoundFx::Buffer SoundFx::Cache::load(std::string_view file) {
  if(file.empty())
    return {};
  std::unique_lock lock(sync);
  if(auto it=files.find(file); it!=files.end()) {
    ++hits;
    moveToFront(it->second);
    return slots[it->second].sound;
    }

  // Resource loading can call an external content provider.
  lock.unlock();
  FrameProfile::Scope timing(FrameProfile::Zone::SoundBufferLoad);
  auto decoded=Resources::loadSoundBuffer(file);
  timing.finish();
  if(decoded.isEmpty())
    return {};
  auto sound=std::make_shared<Tempest::Sound>(std::move(decoded));
  lock.lock();
  const auto size=Tempest::SoundDevice::bufferSize(*sound);
  if(size>budget) {
    ++bypasses;
    return sound;
    }
  if(auto it=files.find(file); it!=files.end()) {
    moveToFront(it->second);
    return slots[it->second].sound;
    }
  auto [it,inserted]=files.try_emplace(std::string(file),kInvalidSlot);
  if(!inserted) {
    moveToFront(it->second);
    return slots[it->second].sound;
    }
  uint32_t idx=kInvalidSlot;
  try {
    idx=allocateSlot();
    }
  catch(...) {
    files.erase(it);
    throw;
    }
  it->second=idx;
  auto& slot=slots[idx];
  slot.key=&it->first;
  slot.sound=sound;
  slot.size=size;
  pushFront(idx);
  bytes+=size;
  while(bytes>budget || files.size()>kMaxEntries) {
    const uint32_t victim=popBack();
    if(victim==kInvalidSlot)
      break;
    auto& s=slots[victim];
    bytes-=s.size;
    const std::string* victimKey=s.key;
    s.key=nullptr;
    s.sound.reset();
    s.size=0;
    s.next=freeHead;
    freeHead=victim;
    if(victimKey!=nullptr) {
      if(auto vit=files.find(*victimKey); vit!=files.end())
        files.erase(vit);
      }
    ++evictions;
    }
  peak=std::max(peak,bytes);
  return sound;
  }

SoundFx::SoundFx(Cache& cache, std::string_view s, Source source) : cache(&cache) {
  if(source==Source::File) {
    if(cache.load(s))
      inst.push_back({std::string(s)});
    return;
    }
  debugName = std::string(s);
  if(s.empty())
    return;
  implLoad(s);
  if(inst.size()!=0)
    return;
  // lowcase?
  std::string name = std::string(s);
  for(auto& i:name)
    i = GothicText::asciiUpper(i);

  if(name!=s) {
    implLoad(name);
    if(inst.size()!=0)
      return;
    }

  const auto slash  = s.find_last_of("/\\");
  const auto base   = (slash==std::string_view::npos) ? s : s.substr(slash+1);
  const bool isWav  = name.size()>=4 && name.compare(name.size()-4, 4, ".WAV")==0;
  const bool isOgg  = name.size()>=4 && name.compare(name.size()-4, 4, ".OGG")==0;
  const bool noExt  = base.find('.')==std::string_view::npos;

  if(isWav || isOgg || noExt) {
    if(cache.load(debugName))
      inst.push_back({debugName});
    else if(name!=s && cache.load(name))
      inst.push_back({name});
    }

  if(inst.size()==0)
    Tempest::Log::d("unable to load sound fx: ",name);
  }

SoundFx::Sample SoundFx::selectSample() const {
  if(inst.size()==0)
    return {};
  const auto& var = inst[size_t(std::rand())%inst.size()];
  if(soundLogEnabled())
    Tempest::Log::i("sfx play: ",debugName.empty() ? std::string_view("<raw>") : std::string_view(debugName)," vol ",var.vol,var.loop ? " loop" : "");
  return {cache->load(var.file),var.vol,var.loop};
  }

Tempest::SoundEffect SoundFx::load(Tempest::SoundDevice &dev, bool& loop) const {
  const auto sample = selectSample();
  if(sample.sound==nullptr)
    return Tempest::SoundEffect();
  Tempest::SoundEffect effect = dev.load(*sample.sound);
  effect.setVolume(sample.volume);
  loop = sample.loop;
  return effect;
  }

bool SoundFx::addVariant(const Def::SoundEffect& sfx) {
  if(!cache->load(sfx.file))
    return false;
  inst.push_back({sfx.file,float(sfx.vol)/127.f,sfx.loop!=0});
  return true;
  }

namespace {
template<class F>
void forEachVariant(std::string_view s, F add) {
  add(GameServices::inst().soundEffect(s));
  for(int i=1;i<100;++i) {
    string_frm name(s,"_A",i);
    if(!add(GameServices::inst().soundEffect(name)))
      break;
    }
  }
}

SoundFx::Candidates SoundFx::candidates(std::string_view name) {
  Candidates groups;
  if(name.empty()) return groups;
  auto scripted=[&](std::string_view key) {
    auto& group=groups.emplace_back();
    forEachVariant(key,[&](const Def::SoundEffect& effect) {
      if(effect.file.empty()) return false;
      group.push_back({effect.file,float(effect.vol)/127.f,effect.loop!=0});
      return true;
      });
    if(group.empty()) groups.pop_back();
    };
  scripted(name);
  std::string upper(name);
  for(auto& c:upper) c=GothicText::asciiUpper(c);
  if(upper!=name) scripted(upper);
  const auto base=name.substr(name.find_last_of("/\\")+1);
  if(upper.ends_with(".WAV") || upper.ends_with(".OGG") || base.find('.')==base.npos) {
    groups.push_back({{std::string(name)}});
    if(upper!=name) groups.push_back({{upper}});
    }
  return groups;
  }

bool SoundFx::prepare(std::string_view name) {
  std::vector<std::string_view> files;
  forEachVariant(name,[&](const Def::SoundEffect& sfx) {
    if(sfx.file.empty())
      return false;
    files.push_back(sfx.file);
    return true;
    });
  return Resources::prepareSoundBuffers(files);
  }

void SoundFx::implLoad(std::string_view s) {
  forEachVariant(s,[this](const Def::SoundEffect& sfx) { return addVariant(sfx); });
  }
