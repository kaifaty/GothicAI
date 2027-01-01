#include "npc.h"

#include "game/gamerules.h"
#include "game/gamehost.h"
#include "game/rpgvocabulary.h"
#include "graphics/effect.h"
#include "graphics/visualfx.h"
#include "utils/hotpath.h"
#include "utils/string_frm.h"
#include "world/benchhooks.h"
#include "world/objects/pfxemitter.h"
#include "world/objects/sound.h"
#include "world/world.h"
#include "world/worldsound.h"

#include <Tempest/Matrix4x4>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Tempest;

int Npc::aiOutputOrderId() const {
  return aiQueue.aiOutputOrderId();
  }

bool Npc::performOutput(const AiQueue::AiAction &act) {
  HotPath::Event event;
  if(act.target==nullptr) //FIXME: target is null after loading
    return true;
  const int order = act.target->aiOutputOrderId();
  if(order<act.i0)
    return false;
  if(aiOutputBarrier>owner.tickCount() && act.target==this && !isPlayer())
    return false;
  // The farthest say nothing and need no length of the line; the others wait for its sound in the queue
  if(aiPolicy!=NpcProcessPolicy::AiFar2) {
    const auto text = act.act==AI_Output ? std::string_view(act.s0) : owner.rules().messageFromSvm(act.s0,hnpc->voice);
    if(!WorldSound::prepareSpeech(owner.rules().resolveOutputAudioCue(text)))
      return false;
    }
  if(aiPolicy>=NpcProcessPolicy::AiFar)
    return true; // don't waste CPU on far-away svm-talks
  //if(act.act!=AI_OutputSvmOverlay && bodyStateMasked()!=BS_STAND)
  //  return false;
  if(act.act==AI_Output           && outputPipe->output   (*this,act.s0))
    return true;
  auto svm = owner.rules().messageFromSvm(act.s0,hnpc->voice);
  if(act.act==AI_OutputSvm        && outputPipe->outputSvm(*this,svm,act.s0,act.target))
    return true;
  if(act.act==AI_OutputSvmOverlay && outputPipe->outputOv(*this,svm,act.s0,act.target))
    return true;
  return false;
  }

bool Npc::haveOutput() const {
  if(owner.tickCount()<aiOutputBarrier)
    return true;
  return aiOutputOrderId()!=std::numeric_limits<int>::max();
  }

uint64_t Npc::speechLeft() const {
  const uint64_t now = owner.tickCount();
  return aiOutputBarrier>now ? aiOutputBarrier-now : 0;
  }

bool Npc::hasOutputQueued() const {
  return aiOutputOrderId()!=std::numeric_limits<int>::max();
  }

bool Npc::isPlayingQueuedAnim() const {
  return aniWaitTime>=owner.tickCount();
  }

void Npc::setAiOutputBarrier(uint64_t dt, bool overlay) {
  aiOutputBarrier = owner.tickCount()+dt;
  if(!overlay)
    outWaitTime = aiOutputBarrier;
  }

void Npc::prefetchAnimationSounds(uint64_t now) {
  if(inTransit() || !owner.isInSfxRange(position(),700.f) || !visual.pose().hasAnimSfx())
    return;
  struct Preview final : AnimationGroundSound {
    explicit Preview(const Npc& npc) : npc(npc) {}
    const Npc& npc;
    bool isInAir() const override { return npc.isInAir(); }
    void emitSoundEffect(std::string_view sound, float, bool) override {
      GameHost::inst().prefetchAnimationSound(sound);
      }
    void emitSoundGround(std::string_view sound, float, bool) override {
      const auto mat=npc.mvAlgo.groundMaterial();
      string_frm name(sound,"_",MaterialGroupNames[uint8_t(mat)]);
      GameHost::inst().prefetchAnimationSound(name);
      }
    } preview(*this);
  // At 20 m/s the extra 7 m cover the next 350 ms. The preview sink
  // leaves playback, animation cursors and the real sound barrier untouched.
  visual.pose().processSfx(preview,now+350,now);
  }

void Npc::emitSoundEffect(std::string_view sound, float range, bool freeSlot) {
  if(isPlayer() && Bench::isActive()) {
    char buf[128];
    std::snprintf(buf,sizeof(buf),"sound %.*s",int(sound.size()),sound.data());
    Bench::note(buf);
    }
  auto sfx = ::Sound(owner,::Sound::T_Regular,sound,centerPosition(),range,freeSlot);
  sfx.play();
  }

void Npc::emitSoundGround(std::string_view sound, float range, bool freeSlot) {
  // pressed into a wall the body stands (Pose::setHalt): the run loop under the stand does not step aloud
  if(wallReach().press>0.5f)
    return;
  auto mat = mvAlgo.groundMaterial();
  string_frm buf(sound,"_",MaterialGroupNames[uint8_t(mat)]);
  auto sfx = ::Sound(owner,::Sound::T_Regular,buf,{x,y,z},range,freeSlot);
  sfx.play();
  }

void Npc::emitSoundSVM(std::string_view svm) {
  if(hnpc->voice==0)
    return;
  char frm [32]={};
  std::snprintf(frm,sizeof(frm),"%.*s",int(svm.size()),svm.data());

  char name[32]={};
  std::snprintf(name,sizeof(name),frm,int(hnpc->voice));
  emitSoundEffect(name,2500,true);
  }

void Npc::tickPeeStream() {
  // a man relieving himself in front of the kneeling hero (mercy.py's humiliation): the game's own stream
  // (PEE of S_PEE) is aimed at him. Not bound to a bone, whose axes turn with the pose: the emitter stands
  // at the pelvis and faces where the npc faces
  const auto* hero   = owner.player();
  const bool  peeing = visual.pose().isInAnim("S_PEE") || visual.pose().isInAnim("T_STAND_2_PEE");
  bool        aim    = false;
  if(peeing && hero!=nullptr && hero!=this && hero->playerKneeling && !isDown() && !isDead()) {
    const float dx = hero->x-x, dz = hero->z-z;
    const float d  = std::sqrt(dx*dx+dz*dz);
    const float da = std::fmod(angleDir(dx,dz)-rotation()+540.f,360.f)-180.f;
    aim = d<200.f && std::abs(da)<45.f;
    }
  visual.setMutedPfx(aim ? "PEE" : "");
  const bool on = aim && visual.pose().isInAnim("S_PEE");
  if(on!=bool(peeStream)) {
    peeStream.reset();
    if(on) {
      peeStream = std::make_unique<Effect>(PfxEmitter(owner,"PFX_GAI_PEE"),"");
      peeStream->setActive(true);
      peeStream->setLooped(true);
      }
    }
  if(!peeStream)
    return;
  Matrix4x4  mt = transform();
  const Vec3 at = mapBone("BIP01 PELVIS");
  mt.set(3,0,at.x);
  mt.set(3,1,at.y);
  mt.set(3,2,at.z);
  peeStream->setObjMatrix(mt);
  }

void Npc::startEffect(Npc& to, const VisualFx& vfx) {
  Effect e(vfx,owner,*this,SpellFxKey::Cast);
  e.setActive(true);
  e.setTarget(&to);
  visual.startEffect(owner, std::move(e), 0, true);
  }

void Npc::stopEffect(const VisualFx& vfx) {
  visual.stopEffect(vfx);
  }

void Npc::runEffect(Effect&& e) {
  visual.startEffect(owner, std::move(e), 0, true);
  }

void Npc::setTalkPartner(Npc* other, uint64_t ms) {
  if(other==this)
    return;
  talkWith  = other;
  talkUntil = owner.tickCount() + ms;
  }

Npc* Npc::talkPartner() const {
  static const float maxDist = 2000; // further away it is not a conversation any more
  if(talkWith==nullptr || talkUntil<=owner.tickCount() || talkWith->isDead())
    return nullptr;
  if((talkWith->position()-position()).quadLength()>maxDist*maxDist)
    return nullptr;
  return talkWith;
  }

std::vector<::DlgChoice> Npc::dialogChoices(Npc& player,const std::vector<uint32_t> &except,bool includeImp) {
  return owner.rules().dialogChoices(player.handlePtr(),this->handlePtr(),except,includeImp);
  }
