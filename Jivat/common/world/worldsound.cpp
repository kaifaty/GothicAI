#include "worldentities.h"
#include "worldsound.h"
#include "world/worldsound_internal.h"
#include "worldsoundcomponents.h"
#include "entitysimulation.h"
#include "loadprobe.h"

#include <Tempest/SoundEffect>
#include <algorithm>
#include <cstddef>
#include <cstdlib>

#include "camera.h"
#include "settings.h"
#include "game/gamehost.h"
#include "graphics/waterfalls.h"
#include "graphics/worldview.h"
#include "game/definitions/musicdefinitions.h"
#include "world/triggers/abstracttrigger.h"
#include "physics/dynamicworld.h"
#include "world/objects/npc.h"
#include "world/objects/sound.h"
#include "sound/soundfx.h"
#include "utils/string_frm.h"
#include "world.h"
#include "resources.h"
#include "world/benchhooks.h"
#include "frameprofile.h"

namespace {
bool lazyVobSounds() {
  static const bool enabled = [] {
    const char* value = std::getenv("JIVAT_LAZY_VOB_SOUNDS");
    return value==nullptr || std::string_view(value)!="0";
    }();
  return enabled;
  }

bool usesSimulationAudioClock() {
  // isActive covers load-finalize animation updates, before body tracing starts. Normal play keeps
  // the existing OpenAL lifecycle; a benchmark must not change gameplay when rendering is slower.
  return Resources::isHeadless() || Bench::isActive();
  }

// Air sounds as heard with the head under water: weak, and the high part is all but gone
constexpr float UnderWaterGain = 0.5f, UnderWaterHigh = 0.03f;

// Where every run must go the same way a line begins in its own tick, however long its file takes
bool usesSpeechLoader() {
  static const bool enabled = [] {
    const char* value = std::getenv("JIVAT_SPEECH_ASYNC");
    return value==nullptr || std::string_view(value)!="0";
    }();
  return enabled && !Resources::isHeadless() && !Bench::steppedClock();
  }
}

const float WorldSound::maxDist   = 7000; // 70 meters
const float WorldSound::talkRange = 2000;

struct WorldSound::WSound final {
  Sound          current;
  const SoundFx* eff[2] = {};
  std::string    pending[2];

  std::string    vobName;
  Tempest::Vec3  pos;
  float          sndRadius      = 2500;

  bool           loop             = false;
  bool           active           = false;
  bool           inActiveList     = false;
  bool           queuedReactivate = false;
  size_t         nextReactivated  = kInvalidIdx;
  uint64_t       delay            = 0;
  uint64_t       delayVar         = 0;
  uint64_t       restartTimeout   = 0;

  gtime          sndStart;
  gtime          sndEnd;
  };

bool WorldSound::needsTick(const WSound& w) noexcept {
  return w.active || !w.pending[0].empty() || !w.pending[1].empty();
  }

void WorldSound::debugWorldEffSnapshots(std::vector<WorldEffDebugSnapshot>& out) const {
  out.clear();
  out.reserve(worldEff.size());
  for(const auto& w : worldEff) {
    WorldEffDebugSnapshot snap;
    snap.active         = w.active;
    snap.restartTimeout = w.restartTimeout;
    snap.pending0       = w.pending[0].size();
    snap.pending1       = w.pending[1].size();
    snap.currentEmpty     = w.current.isEmpty();
    snap.inActiveList     = w.inActiveList;
    snap.queuedReactivate = w.queuedReactivate;
    snap.nextReactivated  = w.nextReactivated;
    out.push_back(snap);
    }
  }

struct WorldSound::Zone final {
  Tempest::Vec3 bbox[2]={};
  std::string   name;
  bool          authored = false;
  bool          checkPos(const Tempest::Vec3& v) const { return checkPos(v.x, v.y, v.z); }
  bool          checkPos(float x, float y, float z) const {
    return
        bbox[0].x <= x && x<bbox[1].x &&
        bbox[0].y <= y && y<bbox[1].y &&
        bbox[0].z <= z && z<bbox[1].z;
    }
  };

bool WorldSound::Effect::isEmpty() const {
  return simulationWorld==nullptr ? eff.isEmpty() : false;
  }

bool WorldSound::Effect::isFinished() const {
  if(simulationWorld==nullptr)
    return eff.isFinished();
  const auto now = simulationWorld->tickCount();
  return !simulationPlaying || (now>=simulationStartedAt && now-simulationStartedAt>=simulationDuration);
  }

uint64_t WorldSound::Effect::timeLength() const {
  return simulationWorld==nullptr ? eff.timeLength() : simulationDuration;
  }

void WorldSound::Effect::play() {
  // This is a no-op only for the empty headless effect. Rendered benchmarks retain real playback.
  eff.play();
  if(simulationWorld==nullptr)
    return;
  simulationStartedAt = simulationWorld->tickCount();
  simulationPlaying = true;
  }

void WorldSound::Effect::setOcclusion(float v) {
  occ = v;
  eff.setVolume(occ*vol);
  }

void WorldSound::Effect::setVolume(float v) {
  vol = v;
  eff.setVolume(occ*vol);
  }

void WorldSound::Effect::setMuffled(bool m) {
  if(muffled==m)
    return;
  muffled = m;
  eff.setLowPass(m ? UnderWaterGain : 1.f, m ? UnderWaterHigh : 1.f);
  }

WorldSound::WorldSound(GameSession &game, World& owner)
  :game(game), owner(owner) {
  // Keep the content layer ahead of imported zones. Later overlays win.
  if(auto* defs = GameHost::inst().musicDefinitions()) {
    const auto world = Resources::toUpperAscii(owner.name());
    for(auto& area : defs->areas()) {
      if(area.world!=world)
        continue;
      Zone z;
      z.authored = true;
      z.name = area.tag;
      z.bbox[0] = {area.min[0],area.min[1],area.min[2]};
      z.bbox[1] = {area.max[0],area.max[1],area.max[2]};
      zones.emplace_back(std::move(z));
      }
    }
  plPos = {-1000000,-1000000,-1000000};
  effect.reserve(256);
  if(Settings::exists())
    Settings::inst().onSettingsChanged.bind(this,&WorldSound::onSettingsChanged);
  }

void WorldSound::enableComponentStream() {
  if(lazyVobSounds() && !usesSimulationAudioClock())
    components=std::make_unique<Components>(*this);
  }

WorldSound::~WorldSound() {
  if(Settings::exists())
    Settings::inst().onSettingsChanged.ubind(this,&WorldSound::onSettingsChanged);
  }

void WorldSound::addZone(const WorldEntities::Music& music,const asset::Aabb& bounds) {
  LoadProbe::Vobs::Scope probe("sound");
  Zone z;
  z.bbox[0]={bounds.min.x,bounds.min.y,bounds.min.z};
  z.bbox[1]={bounds.max.x,bounds.max.y,bounds.max.z};
  z.name=music.name;
  if(music.fallback) def=std::make_unique<Zone>(std::move(z));
  else zones.emplace_back(std::move(z));
  }

void WorldSound::addSound(const WorldEntities::Sound& sound,const Tempest::Vec3& position) {
  LoadProbe::Vobs::Scope probe("sound");
  WSound s;
  s.vobName=sound.name;
  s.loop=sound.mode==uint8_t(asset::SoundMode::LOOP);
  s.active=sound.enabled;
  s.delay=uint64_t(sound.delay*1000);
  s.delayVar=uint64_t(sound.variation*1000);
  s.pos=position;
  s.sndRadius=sound.radius;
  const auto time=[](float h) { return gtime(int(h),int(h*60)%60); };
  s.sndStart=time(sound.startHour);
  s.sndEnd=time(sound.endHour);
  auto clip=[&](size_t index,const std::string& name) {
    if(lazyVobSounds()) s.pending[index]=name;
    else s.eff[index]=GameHost::inst().loadSoundFx(name);
    };
  clip(0,sound.clip);
  if(!sound.alternate.empty()) clip(1,sound.alternate);

  worldEff.emplace_back(std::move(s));
  const size_t idx = worldEff.size() - 1;
  worldEffByName[worldEff[idx].vobName].push_back(idx);
  if(needsTick(worldEff[idx])) {
    worldEff[idx].inActiveList = true;
    activeWorldEff.push_back(idx);
    }
  worldEffDirty = true;
  }

bool WorldSound::prepareSpeech(std::string_view s) {
  return !usesSpeechLoader() || Resources::requestSpeech(s);
  }

Sound WorldSound::addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t& timeLen,
                              std::shared_ptr<LipSync::Track>* voice) {
  if(!isInListenerRange(pos,range))
    return Sound();
  const auto  line = Resources::loadSpeech(s,voice!=nullptr);
  const auto& snd  = line->sound;
  if(snd.isEmpty())
    return Sound();
  if(voice!=nullptr)
    *voice = line->lips;

  auto ret = usesSimulationAudioClock() ? implAddSimulationSound(snd, 1.f, pos, range) :
                                         implAddSound(GameHost::inst().loadSound(game,snd), pos, range);
  if(ret.isEmpty())
    return Sound();

  //WA for https://github.com/Try/OpenGothic/issues/922
  static float fixupMultiplyer = 2.f;

  std::lock_guard<std::mutex> guard(sync);
  initSlot(*ret.val);
  ret.setVolume(fixupMultiplyer);
  timeLen = snd.timeLength();
  effect.emplace_back(ret.val);
  return ret;
  }

Sound WorldSound::implAddSound(const SoundFx& eff, const Tempest::Vec3& pos, float rangeMax) {
  if(usesSimulationAudioClock()) {
    const auto sample = eff.selectSample();
    if(sample.sound==nullptr)
      return Sound();
    auto ret = implAddSimulationSound(*sample.sound,sample.volume,pos,rangeMax);
    ret.setLooping(sample.loop);
    return ret;
    }
  bool loop = false;
  auto ret = implAddSound(GameHost::inst().loadSound(game,eff,loop), pos,rangeMax);
  ret.setLooping(loop);
  return ret;
  }

Sound WorldSound::implAddSound(Tempest::SoundEffect&& eff, const Tempest::Vec3& pos, float rangeMax) {
  if(eff.isEmpty())
    return Sound();
  auto ex = std::make_shared<Effect>();
  eff.setPosition(pos);
  eff.setMaxDistance(rangeMax);

  ex->eff     = std::move(eff);
  ex->pos     = pos;
  ex->vol     = ex->eff.volume();
  ex->maxDist = rangeMax;
  ex->setOcclusion(0);

  return Sound(ex, pos);
  }

Sound WorldSound::implAddSimulationSound(const Tempest::Sound& snd, float volume, const Tempest::Vec3& pos, float rangeMax) {
  if(snd.isEmpty())
    return Sound();
  auto ex = std::make_shared<Effect>();
  ex->simulationWorld = &owner;
  ex->simulationDuration = snd.timeLength();
  if(!Resources::isHeadless()) {
    // The SoundFx sample was already selected. Loading its raw buffer consumes no second RNG draw.
    ex->eff = GameHost::inst().loadSound(game,snd);
    ex->eff.setPosition(pos);
    ex->eff.setMaxDistance(rangeMax);
    }
  ex->pos = pos;
  ex->vol = volume;
  ex->maxDist = rangeMax;
  ex->setOcclusion(0);
  return Sound(ex,pos);
  }

// The attached voice has exactly one owner. It never enters the world's
// persistent source list or the shared one-shot queue.
bool WorldSound::wantsAttachment(const WorldEntities::Sound& source,const Tempest::Vec3& position) const {
  return worldSoundsEnabled && source.enabled && isInListenerRange(position,source.radius);
  }

void WorldSound::updateAttachment(Sound& voice,const WorldEntities::Sound& source,const Tempest::Vec3& position) {
  std::lock_guard<std::mutex> guard(sync);
  if(!wantsAttachment(source,position)) {
    voice=Sound();
    return;
    }
  if(voice.isEmpty()) {
    const auto* fx=GameHost::inst().loadSoundFx(source.clip);
    if(!fx) return;
    voice=implAddSound(*fx,position,source.radius);
    if(voice.isEmpty()) return;
    voice.setVolume(voice.volume()*source.volume/100.f);
    voice.setLooping(true);
    voice.setAmbient(source.ambient || !source.obstruction);
    voice.play();
    }
  auto& slot=*voice.val;
  voice.pos=position;
  if(slot.pos!=position) {
    slot.pos=position;
    slot.eff.setPosition(position);
    }
  tickSlot(slot);
  }

void WorldSound::tick(Npc& player) {
  FrameProfile::Scope timing(FrameProfile::Zone::Sound);
  std::lock_guard<std::mutex> guard(sync);
  lastTickFreeSlotVisited = 0;
  lastTickWorldEffVisited = 0;

  auto* camera = GameHost::inst().sessionCamera(game);
  if(camera==nullptr)
    return;
  auto cx = camera->listenerPosition();
  plPos = cx.pos;
  underWater = camera->isInWater(); // the same line as in the picture

  GameHost::inst().updateListenerPos(game,cx);

  if(worldSoundsDirty) {
    worldSoundsEnabled = Settings::getI("SOUND","worldSounds")!=0;
    worldSoundsDirty = false;
    }
  const bool worldSounds = worldSoundsEnabled;

  if(reactivatedHead != kInvalidIdx) {
    if(worldEff[reactivatedHead].nextReactivated == kInvalidIdx) {
      const size_t idx = reactivatedHead;
      auto& w = worldEff[idx];
      reactivatedHead    = kInvalidIdx;
      w.nextReactivated  = kInvalidIdx;
      w.queuedReactivate = false;
      ++lastTickWorldEffVisited;
      if(needsTick(w) && !w.inActiveList) {
        auto it = std::lower_bound(activeWorldEff.begin(), activeWorldEff.end(), idx);
        activeWorldEff.insert(it, idx);
        w.inActiveList = true;
        }
      } else {
      const size_t oldSize = activeWorldEff.size();
      while(reactivatedHead != kInvalidIdx) {
        const size_t idx = reactivatedHead;
        auto& w = worldEff[idx];
        reactivatedHead    = w.nextReactivated;
        w.nextReactivated  = kInvalidIdx;
        w.queuedReactivate = false;
        ++lastTickWorldEffVisited;
        if(needsTick(w) && !w.inActiveList) {
          activeWorldEff.push_back(idx);
          w.inActiveList = true;
          }
        }
      if(activeWorldEff.size() > oldSize) {
        const auto mid = activeWorldEff.begin() + static_cast<std::ptrdiff_t>(oldSize);
        std::sort(mid, activeWorldEff.end());
        if(oldSize > 0)
          std::inplace_merge(activeWorldEff.begin(), mid, activeWorldEff.end());
        }
      }
    }

  if(worldSounds) {
    constexpr float margin = 500.f; // 5 m cache radius around listener
    if(worldEffDirty || (plPos-cachedEffPos).quadLength()>margin*margin) {
      cachedEffPos = plPos;
      worldEffDirty = false;
      nearbyWorldEff.clear();
      for(const size_t idx : activeWorldEff) {
        ++lastTickWorldEffVisited;
        const auto& i = worldEff[idx];
        const float reach = i.sndRadius + 2000.f + margin;
        if(!i.current.isEmpty() || (i.pos-cachedEffPos).quadLength()<reach*reach)
          nearbyWorldEff.push_back(idx);
        }
      }

    unsigned loadsLeft = 2;
    bool preparing = false;
    size_t write = 0;
    bool retiredAny = false;
    for(size_t k = 0; k < nearbyWorldEff.size(); ++k) {
      const size_t idx = nearbyWorldEff[k];
      ++lastTickWorldEffVisited;
      auto& i = worldEff[idx];

      if(!i.pending[0].empty() || !i.pending[1].empty()) {
        // Prefetch 20 m beyond the radius; playback still starts at radius + 8 m.
        const float preloadDist = i.sndRadius + 2000.f;
        if((i.pos-plPos).quadLength()<preloadDist*preloadDist) {
          for(size_t s=0;s<2 && loadsLeft>0;++s) {
            if(i.pending[s].empty())
              continue;
            const bool audible = isInListenerRange(i.pos,i.sndRadius);
            if(!audible && preparing)
              continue;
            FrameProfile::Scope loading(FrameProfile::Zone::VobSoundLoad);
            // Reserve load slots for audible sounds while a prefetch is pending.
            if(!audible && !GameHost::inst().prepareSoundFx(i.pending[s])) {
              preparing = true;
              continue;
              }
            i.eff[s] = GameHost::inst().loadSoundFx(i.pending[s]);
            // An unsuccessful load is final, just as with eager loading.
            i.pending[s].clear();
            --loadsLeft;
            }
          }
        }

      do {
        if(!i.active || !i.current.isFinished())
          break;
        if(i.current.isFinished())
          i.current = Sound();

        if(i.restartTimeout>owner.tickCount() && !i.loop)
          break;

        if(!isInListenerRange(i.pos,i.sndRadius))
          break;

        auto time = owner.time();
        time = gtime(0,time.hour(),time.minute());

        const SoundFx* snd = nullptr;
        if(i.sndStart<= time && time<i.sndEnd) {
          snd = i.eff[0];
          } else {
          snd = i.eff[1];
          }

        if(snd==nullptr || replacedByWater(snd->name(),i.pos))
          break;

        i.current = implAddSound(*snd,i.pos,i.sndRadius);
        if(!i.current.isEmpty()) {
          effect.emplace_back(i.current.val);
          i.current.play();
          }

        i.restartTimeout = owner.tickCount() + i.delay;
        if(i.delayVar>0)
          i.restartTimeout += uint64_t(std::rand())%i.delayVar;

        if(!i.loop)
          i.active = false;
        } while(false);

      if(!needsTick(i)) {
        i.inActiveList = false;
        retiredAny = true;
        } else {
        nearbyWorldEff[write++] = idx;
        }
      }
    nearbyWorldEff.resize(write);

    if(retiredAny) {
      size_t activeWrite = 0;
      for(size_t k = 0; k < activeWorldEff.size(); ++k) {
        const size_t idx = activeWorldEff[k];
        ++lastTickWorldEffVisited;
        if(worldEff[idx].inActiveList)
          activeWorldEff[activeWrite++] = idx;
        }
      activeWorldEff.resize(activeWrite);
      }
    }

  tickWater(owner.tickCount());
  tickSlot(effect);
  tickSlot(effect3d);
  for(auto it = freeSlot.begin(); it != freeSlot.end();) {
    ++lastTickFreeSlotVisited;
    auto& slot = *it->second;
    if(slot.isFinished() && !slot.loop) {
      it = freeSlot.erase(it);
      continue;
      }
    tickSlot(slot);
    ++it;
    }
  tickSoundZone(player);
  }

std::vector<std::pair<std::string,bool>> WorldSound::sourceSnapshot() const {
  std::vector<std::pair<std::string,bool>> sources;
  sources.reserve(worldEff.size());
  for(const auto& src:worldEff)
    sources.emplace_back(src.vobName,src.active);
  return sources;
  }

bool WorldSound::execTriggerEvent(const TriggerEvent& e) {
  std::lock_guard<std::mutex> guard(sync);
  lastExecTriggerVisited = 0;
  bool emitted=components && owner.components().activateSound(e.target);
  const auto it = worldEffByName.find(e.target);
  if(it==worldEffByName.end())
    return emitted;
  for(const size_t idx : it->second) {
    ++lastExecTriggerVisited;
    auto& w = worldEff[idx];
    if(!w.active) {
      w.active = true;
      worldEffDirty = true;
      }
    if(!w.inActiveList && !w.queuedReactivate) {
      w.nextReactivated = reactivatedHead;
      reactivatedHead = idx;
      w.queuedReactivate = true;
      }
    emitted = true;
    }
  return emitted;
  }

WorldSound::Zone* WorldSound::zoneAt(const Tempest::Vec3& position) {
  if(currentZone && !currentZone->authored && currentZone->checkPos(position)) return currentZone;
  // Overlaps retain the current zone, then prefer the last imported match.
  for(auto it=zones.rbegin();it!=zones.rend();++it)
    if(!it->authored && it->checkPos(position)) return &*it;
  return def.get();
  }

bool WorldSound::daytime(gtime time) {
  return gtime(4,0)<=time && time<=gtime(21,0);
  }

void WorldSound::tickSoundZone(Npc& player) {
  if(owner.tickCount()<nextSoundUpdate)
    return;
  Zone* zone = nullptr;
  const bool hasAreas = !zones.empty() && zones.front().authored;
  if(hasAreas) {
    const auto pos = player.position();
    for(auto& z:zones) {
      if(!z.authored)
        break;
      if(z.checkPos(pos))
        zone = &z;
      }
    }
  nextSoundUpdate = owner.tickCount()+(hasAreas ? 250 : 5000);
  if(zone==nullptr)
    zone=zoneAt(plPos);
  bool isDay = daytime(owner.time().timeInDay());
  bool  isFgt = owner.isTargeted(player) || player.isDead();

  MusicTags mode = MUSIC_STD;
  if(isFgt) {
    if(player.weaponState()==WeaponState::NoWeapon) {
      mode  = MUSIC_THR;
      } else {
      mode = MUSIC_FGT;
      }
    }
  MusicTags tags = mkMusicTags(isDay ? MUSIC_DAY : MUSIC_NGT,mode);

  if(currentTags==tags) {
    if(currentZone==zone)
      return;
    // Crossing between boxes of one place must not restart a pending phrase wait.
    if(zone && zone->authored && currentZone && currentZone->authored && currentZone->name==zone->name) {
      currentZone = zone;
      return;
      }
    }

  currentZone = zone;
  currentTags = tags;

  if(zone!=nullptr && zone->authored) {
    setMusic(zone->name,tags);
    return;
    }

  Zone*     zTry[]    = {zone, def.get()};
  MusicTags dayTry[]  = {isDay ? MUSIC_DAY : MUSIC_NGT, MUSIC_DAY};
  MusicTags modeTry[] = {mode, mode==MUSIC_THR ? MUSIC_FGT : MUSIC_STD, MUSIC_STD};

  // multi-fallback strategy
  for(auto zone:zTry)
    for(auto day:dayTry)
      for(auto mode:modeTry) {
        if(zone==nullptr)
          continue;
        const size_t sep = zone->name.find('_');
        const char*  tag = zone->name.c_str();
        if(sep!=std::string::npos)
          tag = tag+sep+1;

        tags = mkMusicTags(day,mode);
        if(setMusic(tag,tags))
          return;
        }
  }

void WorldSound::tickSlot(std::vector<PEffect>& effect) {
  for(size_t i=0;i<effect.size();) {
    auto& e = *effect[i];
    if(e.isFinished() && !(e.loop && e.active)){
      effect[i]=std::move(effect.back());
      effect.pop_back();
      continue;
      }
    tickSlot(e);
    ++i;
    }
  }

void WorldSound::setRivers(std::shared_ptr<const RiverStateLoad> state) {
  if(state==nullptr || Resources::isHeadless())
    return;
  water = std::make_unique<WaterSound>();
  water->setRivers(std::move(state));
  }

void WorldSound::setPaused(bool paused) {
  if(water!=nullptr)
    water->setPaused(paused);
  }

void WorldSound::tickWater(uint64_t now) {
  if(water==nullptr)
    return;
  water->update();
  if(auto* view = owner.view(); view!=nullptr && water->ready()) {
    // The falls come with the landscape.
    auto& system = view->waterfalls();
    if(const auto version = system.dataVersion(); version!=fallsVersion) {
      fallsVersion = version;
      std::vector<WaterSound::Patch> falls;
      for(auto& b:system.allBasins()) {
        if(b.chutes.empty())
          falls.push_back(WaterSound::fall(b.baseCenter,2.f*b.halfWidthCm,b.heightCm));
        for(auto& c:b.chutes)
          falls.push_back(WaterSound::fall(c.baseCenter,2.f*c.halfWidthCm,c.heightCm));
        }
      water->setFalls(std::move(falls));
      }
    }
  water->setLowPass(underWater ? UnderWaterGain : 1.f, underWater ? UnderWaterHigh : 1.f);
  water->tick(GameHost::inst().waterSounds(),plPos,now,worldSoundsEnabled,
              [this](const Tempest::Sound& s) { return GameHost::inst().loadSound(game,s); },
              [this](const Tempest::Vec3& at) { return owner.physic()->soundOclusion(plPos,at); });
  }

bool WorldSound::replacedByWater(std::string_view clip, const Tempest::Vec3& pos) const {
  return water!=nullptr && water->replaces(GameHost::inst().waterSounds(),clip,pos);
  }

void WorldSound::tickSlot(Effect& slot) {
  if(slot.isFinished()) {
    if(!slot.loop)
      return;
    slot.play();
    }

  slot.setMuffled(underWater);
  if(slot.ambient) {
    slot.setOcclusion(1.f);
    } else {
    auto  dyn  = owner.physic();
    auto  head = plPos;
    auto  pos  = slot.pos;
    float occ  = 1;

    if((pos-head).quadLength()<slot.maxDist*slot.maxDist)
      occ = dyn->soundOclusion(head, pos, slot.occlusion);
    slot.setOcclusion(std::max(0.f,1.f-occ));
    }
  }

void WorldSound::initSlot(WorldSound::Effect& slot) {
  slot.setMuffled(underWater);
  auto  dyn = owner.physic();
  auto  pos = slot.pos;
  float occ = dyn->soundOclusion(plPos, pos, slot.occlusion);
  slot.setOcclusion(std::max(0.f,1.f-occ));
  }

bool WorldSound::setMusic(std::string_view zone, MusicTags tags) {
  bool             isDay = (tags&MUSIC_NGT)==0;
  std::string_view smode = "STD";
  if(tags&MUSIC_THR)
    smode = "THR";
  if(tags&MUSIC_FGT)
    smode = "FGT";

  string_frm name(zone,'_',(isDay ? "DAY" : "NGT"),'_',smode);
  return GameHost::inst().setMusic(name,uint8_t(tags));
  }

bool WorldSound::isInListenerRange(const Tempest::Vec3& pos, float sndRgn) const {
  float dist = sndRgn+800;
  return (pos-plPos).quadLength()<dist*dist;
  }

bool WorldSound::canSeeSource(const Tempest::Vec3& p) const {
  auto dyn = owner.physic();
  for(auto& i:effect3d) {
    if(dyn->terrainReady(p,i->pos) && !dyn->ray(p,i->pos).hasCol)
      return true;
    }
  return false;
  }

void WorldSound::aiOutput(const Tempest::Vec3& pos, std::string_view outputname) {
  if(isInListenerRange(pos,talkRange)){
    std::lock_guard<std::mutex> guard(sync);
    GameHost::inst().emitGlobalSound(Resources::loadSoundBuffer(string_frm(outputname,".wav")));
    }
  }
