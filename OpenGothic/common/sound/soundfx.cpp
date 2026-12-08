#include <cstdlib>
#include "soundfx.h"
#include "gameservices.h"
#include "utils/ascii.h"

#include <Tempest/Log>

#include "resources.h"
#include "utils/string_frm.h"

SoundFx::SoundVar::SoundVar(const Def::SoundEffect& sfx, Tempest::Sound &&snd)
  :snd(std::move(snd)),vol(float(sfx.vol)/127.f),loop(sfx.loop!=0){
  }

SoundFx::SoundVar::SoundVar(const float vol, Tempest::Sound &&snd)
  :snd(std::move(snd)),vol(vol/127.f){
  }

SoundFx::SoundFx(std::string_view s) {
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
    auto snd = Resources::loadSoundBuffer(s);
    if(!snd.isEmpty()) {
      inst.emplace_back(127.f,std::move(snd));
      } else if(name!=s) {
      auto upperSnd = Resources::loadSoundBuffer(name);
      if(!upperSnd.isEmpty())
        inst.emplace_back(127.f,std::move(upperSnd));
      }
    }

  if(inst.size()==0)
    Tempest::Log::d("unable to load sound fx: ",name);
  }

SoundFx::SoundFx(Tempest::Sound &&snd) {
  if(!snd.isEmpty())
    inst.emplace_back(127.f,std::move(snd));
  }

SoundFx::Sample SoundFx::selectSample() const {
  if(inst.size()==0)
    return {};
  const auto& var = inst[size_t(std::rand())%inst.size()];
  if(std::getenv("OPENGOTHIC_SOUND_LOG")!=nullptr)
    Tempest::Log::i("sfx play: ",debugName.empty() ? std::string("<raw>") : debugName," vol ",var.vol,var.loop ? " loop" : "");
  return {&var.snd,var.vol,var.loop};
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

void SoundFx::implLoad(std::string_view s) {
  auto& sfx = GameServices::inst().soundEffect(s);
  auto  snd = Resources::loadSoundBuffer(sfx.file);

  if(!snd.isEmpty())
    inst.emplace_back(sfx,std::move(snd));
  loadVariants(s);
  }

void SoundFx::loadVariants(std::string_view s) {
  for(int i=1;i<100;++i) {
    string_frm name(s,"_A",i);
    auto& sfx = GameServices::inst().soundEffect(name);
    auto  snd = Resources::loadSoundBuffer(sfx.file);
    if(snd.isEmpty())
      break;
    inst.emplace_back(sfx,std::move(snd));
    }
  }
