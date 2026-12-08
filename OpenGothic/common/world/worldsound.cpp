#include "worldsound.h"
#include "loadprobe.h"

#include <Tempest/SoundEffect>
#include <cstdlib>

#include "camera.h"
#include "settings.h"
#include "game/gamehost.h"
#include "world/triggers/abstracttrigger.h"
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
    const char* value = std::getenv("OPENGOTHIC_LAZY_VOB_SOUNDS");
    return value==nullptr || std::string_view(value)!="0";
    }();
  return enabled;
  }

bool usesSimulationAudioClock() {
  // isActive covers load-finalize animation updates, before body tracing starts. Normal play keeps
  // the existing OpenAL lifecycle; a benchmark must not change gameplay when rendering is slower.
  return Resources::isHeadless() || Bench::isActive();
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

  bool           loop           = false;
  bool           active         = false;
  uint64_t       delay          = 0;
  uint64_t       delayVar       = 0;
  uint64_t       restartTimeout = 0;

  gtime          sndStart;
  gtime          sndEnd;
  };

struct WorldSound::Zone final {
  Tempest::Vec3 bbox[2]={};
  std::string   name;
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

WorldSound::WorldSound(GameSession &game, World& owner)
  :game(game), owner(owner) {
  plPos = {-1000000,-1000000,-1000000};
  effect.reserve(256);
  if(Settings::exists())
    Settings::inst().onSettingsChanged.bind(this,&WorldSound::onSettingsChanged);
  }

WorldSound::~WorldSound() {
  if(Settings::exists())
    Settings::inst().onSettingsChanged.ubind(this,&WorldSound::onSettingsChanged);
  }

void WorldSound::setDefaultZone(const asset::VZoneMusic &vob) {
  LoadProbe::Vobs::Scope probe("sound");
  def.reset(new Zone());
  def->bbox[0] = {vob.bbox.min.x, vob.bbox.min.y, vob.bbox.min.z};
  def->bbox[1] = {vob.bbox.max.x, vob.bbox.max.y, vob.bbox.max.z};
  def->name    = vob.vob_name;
  }

void WorldSound::addZone(const asset::VZoneMusic &vob) {
  LoadProbe::Vobs::Scope probe("sound");
  Zone z;
  z.bbox[0] = {vob.bbox.min.x, vob.bbox.min.y, vob.bbox.min.z};
  z.bbox[1] = {vob.bbox.max.x, vob.bbox.max.y, vob.bbox.max.z};
  z.name    = vob.vob_name;

  zones.emplace_back(std::move(z));
  }

void WorldSound::addSound(const asset::VSound &vob) {
  LoadProbe::Vobs::Scope probe("sound");
  WSound s;
  s.vobName   = vob.vob_name;
  s.loop      = vob.mode==asset::SoundMode::LOOP;
  s.active    = vob.initially_playing;
  s.delay     = uint64_t(vob.random_delay * 1000);
  s.delayVar  = uint64_t(vob.random_delay_var * 1000);
  if(lazyVobSounds())
    s.pending[0] = vob.sound_name;
  else
    s.eff[0] = GameHost::inst().loadSoundFx(vob.sound_name);

  s.pos       = {vob.position.x,vob.position.y,vob.position.z};
  s.sndRadius = vob.radius;

  if(vob.type==asset::VirtualObjectType::zCVobSoundDaytime) {
    auto& prDay = (const asset::VSoundDaytime&) vob;
    float b     = prDay.start_time;
    float e     = prDay.end_time;

    s.sndStart = gtime(int(b),int(b*60)%60);
    s.sndEnd   = gtime(int(e),int(e*60)%60);
    if(lazyVobSounds())
      s.pending[1] = prDay.sound_name2;
    else
      s.eff[1] = GameHost::inst().loadSoundFx(prDay.sound_name2);
    } else {
    s.sndStart = gtime(0,0);
    s.sndEnd   = gtime(24,0);
    }

  worldEff.emplace_back(std::move(s));
  worldEffDirty = true;
  }

Sound WorldSound::addDlgSound(std::string_view s, const Tempest::Vec3& pos, float range, uint64_t& timeLen,
                              std::shared_ptr<LipSync::Track>* voice) {
  if(!isInListenerRange(pos,range))
    return Sound();
  auto snd = Resources::loadSoundBuffer(s);
  if(snd.isEmpty())
    return Sound();
  if(voice!=nullptr)
    *voice = LipSync::Track::fromSound(snd,s);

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

void WorldSound::tick(Npc& player) {
  FrameProfile::Scope timing(FrameProfile::Zone::Sound);
  std::lock_guard<std::mutex> guard(sync);

  auto* camera = GameHost::inst().sessionCamera(game);
  if(camera==nullptr)
    return;
  auto cx = camera->listenerPosition();
  plPos = cx.pos;

  GameHost::inst().updateListenerPos(game,cx);

  if(worldSoundsDirty) {
    worldSoundsEnabled = Settings::getI("SOUND","worldSounds")!=0;
    worldSoundsDirty = false;
    }
  const bool worldSounds = worldSoundsEnabled;
  if(worldSounds) {
    constexpr float margin = 500.f; // 5 m cache radius around listener
    if(worldEffDirty || (plPos-cachedEffPos).quadLength()>margin*margin) {
      cachedEffPos = plPos;
      worldEffDirty = false;
      nearbyWorldEff.clear();
      for(size_t idx=0; idx<worldEff.size(); ++idx) {
        const auto& i = worldEff[idx];
        const float reach = i.sndRadius + 2000.f + margin;
        if(!i.current.isEmpty() || (i.pos-cachedEffPos).quadLength()<reach*reach)
          nearbyWorldEff.push_back(idx);
        }
      }
    }
  unsigned loadsLeft = 2;
  for(size_t idx:nearbyWorldEff) {
    if(!worldSounds)
      break;
    auto& i = worldEff[idx];

    // Prefetch 20 m beyond the radius; playback still starts at radius + 8 m.
    const float preloadDist = i.sndRadius + 2000.f;
    if((i.pos-plPos).quadLength()<preloadDist*preloadDist) {
      for(size_t s=0;s<2 && loadsLeft>0;++s) {
        if(i.pending[s].empty())
          continue;
        FrameProfile::Scope loading(FrameProfile::Zone::VobSoundLoad);
        i.eff[s] = GameHost::inst().loadSoundFx(i.pending[s]);
        // An unsuccessful load is final, just as with eager loading.
        i.pending[s].clear();
        --loadsLeft;
        }
      }
    if(!i.active || !i.current.isFinished())
      continue;
    if(i.current.isFinished())
      i.current = Sound();

    if(i.restartTimeout>owner.tickCount() && !i.loop)
      continue;

    if(!isInListenerRange(i.pos,i.sndRadius))
      continue;

    auto time = owner.time();
    time = gtime(0,time.hour(),time.minute());

    const SoundFx* snd = nullptr;
    if(i.sndStart<= time && time<i.sndEnd) {
      snd = i.eff[0];
      } else {
      snd = i.eff[1];
      }

    if(snd==nullptr)
      continue;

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
    }

  tickSlot(effect);
  tickSlot(effect3d);
  for(auto& i:freeSlot)
    tickSlot(*i.second);
  tickSoundZone(player);
  }

bool WorldSound::execTriggerEvent(const TriggerEvent& e) {
  bool emitted=false;
  for(auto& i:worldEff)
    if(i.vobName==e.target) {
      i.active = true;
      emitted = true;
      }
  return emitted;
  }

void WorldSound::tickSoundZone(Npc& player) {
  if(owner.tickCount()<nextSoundUpdate)
    return;
  nextSoundUpdate = owner.tickCount()+5*1000;

  Zone* zone = def.get();
  if(currentZone!=nullptr && currentZone->checkPos(plPos)){
    zone = currentZone;
    } else {
    for(auto& z:zones) {
      if(z.checkPos(plPos)) {
        zone = &z;
        }
      }
    }

  gtime time  = owner.time().timeInDay();
  bool  isDay = (gtime(4,0)<=time && time<=gtime(21,0));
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

  if(currentZone==zone && currentTags==tags)
    return;

  currentZone = zone;
  currentTags = tags;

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
      } else {
      ++i;
      }
    }
  for(auto& i:effect) {
    tickSlot(*i);
    }
  }

void WorldSound::tickSlot(Effect& slot) {
  if(slot.isFinished()) {
    if(!slot.loop)
      return;
    slot.play();
    }

  if(slot.ambient) {
    slot.setOcclusion(1.f);
    } else {
    auto  dyn  = owner.physic();
    auto  head = plPos;
    auto  pos  = slot.pos;
    float occ  = 1;

    if((pos-head).quadLength()<slot.maxDist*slot.maxDist)
      occ = dyn->soundOclusion(head, pos);
    slot.setOcclusion(std::max(0.f,1.f-occ));
    }
  }

void WorldSound::initSlot(WorldSound::Effect& slot) {
  auto  dyn = owner.physic();
  auto  pos = slot.pos;
  float occ = dyn->soundOclusion(plPos, pos);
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
    auto rc = dyn->ray(p, i->pos);
    if(!rc.hasCol)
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
