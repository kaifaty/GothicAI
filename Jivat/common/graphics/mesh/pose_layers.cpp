#include "pose.h"

#include <Tempest/Log>

#include "utils/string_frm.h"
#include "stopfoot.h"
#include "xsoma_sidecar.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>

using namespace Tempest;

bool Pose::hasStateSlow(BodyState s) const {
  for(auto& i:lay)
    if(i.bs==s)
      return true;
  return false;
  }

void Pose::updateLayerCache() {
  if(lay.size()==0)
    releaseSamples();
  uint32_t bs = BS_NONE;
  uint8_t  sfx = 0;
  uint8_t  stateMask = 0;
  bool     attack = false;
  bool     idle = true;
  bool     itemInHand = false;
  const Animation::Sequence* standBase = nullptr;
  bool     multiStandBase = false;
  for(const auto& i:lay) {
    const bool handItem = (i.bs==BS_ITEMINTERACT && i.seq->layer==21);
    if(handItem) {
      itemInHand = true;
      } else {
      bs = std::max(bs,uint32_t(i.bs&(BS_MAX | BS_FLAG_MASK)));
      if(standBase!=nullptr)
        multiStandBase = true;
      else
        standBase = i.seq;
      }
    if(i.seq!=nullptr && (i.seq->data!=nullptr || (useXsomaSidecars && i.seq->xsoma!=nullptr))) {
      const auto& d = seqData(i.seq);
      if(!d.sfx.empty() || !d.gfx.empty())
        ++sfx;
      }
    if(i.seq->isAttackAnim())
      attack = true;
    if(!i.seq->isIdle())
      idle = false;
    switch(i.bs) {
      case BS_MOBINTERACT: stateMask |= StateMobInteract; break;
      case BS_CLIMB:       stateMask |= StateClimb;       break;
      case BS_HIT:         stateMask |= StateHit;         break;
      case BS_PARADE:      stateMask |= StateParade;      break;
      default: break;
      }
    }
  cachedBodyState  = BodyState(bs);
  hasSfx           = sfx;
  cachedStateMask  = stateMask;
  cachedAttackAnim = attack;
  cachedIdle       = idle;
  cachedItemInHand = itemInHand;
  cachedStanding   = !multiStandBase && standBase!=nullptr &&
                     !isTransitionSeq(standBase) && standBase->standingAnim;
  }

bool Pose::hasStateFlag(BodyState f) const {
  for(auto& i:lay)
    if((i.bs & (BS_FLAG_MASK | BS_MOD_MASK))==f)
      return true;
  return false;
  }

bool Pose::isLoopSeq(const Animation::Sequence* seq) const {
  if(seq==nullptr)
    return false;
  return (useXsomaSidecars && seq->xsoma!=nullptr) ? seq->xsoma->loop : (seq->animCls==Animation::Loop);
  }

bool Pose::isTransitionSeq(const Animation::Sequence* seq) const {
  if(seq==nullptr)
    return false;
  return (useXsomaSidecars && seq->xsoma!=nullptr) ? !seq->xsoma->loop : (seq->animCls==Animation::Transition);
  }

bool Pose::pinAttack(const Animation::Sequence& seq) {
  // Physical hits sample the hand trajectory starting at the first attack tick.
  // A cold request must not start a damage window or consume combo input yet.
  if((useXsomaSidecars && seq.xsoma) || !seq.data || !seq.data->streamed())
    return true;
  if(pinnedSamples(*seq.data)) return true;
  auto lease=seq.data->acquire();
  if(!lease) return false;
  samplePins.ensure().push_back({seq.data.get(),std::move(lease)});
  return true;
  }

bool Pose::startAnim(const AnimationSolver& solver, const Animation::Sequence *sq, uint8_t comb, BodyState bs,
                     StartHint hint, uint64_t tickCount) {
  if(sq==nullptr)
    return false;
  // NOTE: zero stands for no-comb, other numbers are comb-index+1
  comb = std::min<uint8_t>(comb, uint8_t(sq->comb.size()));

  const bool force = (hint&Force);

  for(auto& i:lay)
    if(i.seq->layer==sq->layer) {
      const bool hasNext   = !i.seq->next.empty();
      const bool finished  = i.seq->isFinished(layerTime(i,tickCount),i.sAnim,combo.len(),useXsomaSidecars) && !hasNext && !isLoopSeq(i.seq);
      const bool interrupt = force || i.seq->canInterrupt(layerTime(i,tickCount),i.sAnim,combo.len(),useXsomaSidecars);
      if(i.seq==sq && i.comb==comb && !finished) {
        const bool changed=i.bs!=bs;
        i.bs = bs;
        if(changed) {
          updateLayerCache();
          recordLogicalInput(LogicalInput::Kind::LayerSet,&i,tickCount);
          }
        return true;
        }
      if(!interrupt && !finished)
        return false;
      if(i.bs==BS_ITEMINTERACT) {
        stopItemStateAnim(solver,tickCount);
        return false;
        }
      //WA: Emulate behaviour of vanilla: lurker skips transition animations when entering the water
      const bool swimFix = (i.sAnim==tickCount && i.bs==BS_SWIM && bs==BS_SWIM);
      const Animation::Sequence* tr=nullptr;
      if(i.seq->shortName!=nullptr && sq->shortName!=nullptr && !swimFix) {
        tr = footTransition(solver,i,*sq,tickCount);
        if(tr==nullptr) {
          string_frm tansition("T_",i.seq->shortName,"_2_",sq->shortName);
          tr = solver.solveFrm(tansition);
          }
        }
      if(tr==nullptr && sq->shortName!=nullptr && i.bs==BS_STAND) {
        string_frm tansition("T_STAND_2_",sq->shortName);
        tr = solver.solveFrm(tansition);
        }
      if(tr==nullptr && i.seq->shortName!=nullptr && bs==BS_STAND) {
        string_frm tansition("T_",i.seq->shortName,"_2_STAND");
        tr = solver.solveFrm(tansition);
        bs = tr ? i.bs : bs;
        }
      onRemoveLayer(i,LogicalInput::Cause::Explicit,tickCount);
      i.seq      = tr ? tr : sq;
      i.sAnim    = tickCount;
      i.sOrigin  = tickCount;
      i.comb     = comb;
      i.bs       = bs;
      onAddLayer(i,LogicalInput::Cause::Explicit,tickCount);
      updateLayerCache();
      return true;
      }
  addLayer(sq,bs,comb,tickCount);
  return true;
  }

const Animation::Sequence* Pose::footTransition(const AnimationSolver& solver, const Layer& l,
                                                const Animation::Sequence& to, uint64_t tickCount) const {
  // out of a moving loop that is nearer to its half than to its start: the transition from the right foot, if any
  auto& from = *l.seq;
  if(!StopFoot::enabled() || !isLoopSeq(&from) || (from.data==nullptr && !(useXsomaSidecars && from.xsoma!=nullptr)) || from.reverse)
    return nullptr;
  const auto&    fd     = seqData(&from);
  const uint32_t frames = fd.loopFrames();
  if(frames==fd.numFrames)
    return nullptr; // stands in place
  const uint64_t now = layerTime(l,tickCount);
  if(now<l.sAnim || !StopFoot::isRight(StopFoot::phase(now-l.sAnim,fd.fpsRate,frames)))
    return nullptr;
  const std::string right = StopFoot::rightName(from.shortName);
  if(right.empty())
    return nullptr;
  string_frm tansition("T_",right,"_2_",to.shortName);
  auto ret = solver.solveFrm(tansition);
  if(ret!=nullptr && !ret->isSettle())
    ret = nullptr; // the base's only right clip, T_WALKR_2_WALK, was cut for an older walk loop: see stopfoot.h
  static const bool log = std::getenv("JIVAT_STOPFOOT_LOG")!=nullptr;
  if(log)
    Log::i("stopfoot: ",from.name," -> ",to.name,": ",ret ? ret->name.c_str() : "no right transition");
  return ret;
  }

bool Pose::stopAnim(std::string_view name, bool atEase) {
  bool done=false;
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    bool rm = (name.empty() || lay[i].seq->name==name);
    if(itemUseSt!=0 && lay[i].bs==BS_ITEMINTERACT)
      rm = false;

    if(!rm) {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      } else {
      if(atEase && blend && blend.prepared)
        blend->easeOut(lay[i].seq);
      onRemoveLayer(lay[i]);
      done=true;
      }
    }
  lay.resize(ret);
  if(done)
    updateLayerCache();
  return done;
  }

bool Pose::stopWalkAnim() {
  bool done=false;
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    if(lay[i].bs!=BS_RUN && lay[i].bs!=BS_SPRINT && lay[i].bs!=BS_SNEAK && lay[i].bs!=BS_WALK) {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      } else {
      onRemoveLayer(lay[i]);
      done=true;
      }
    }
  lay.resize(ret);
  if(done)
    updateLayerCache();
  return done;
  }

void Pose::interrupt() {
  size_t ret=0;
  for(size_t i=0;i<lay.size();++i) {
    if(BS_FLAG_INTERRUPTABLE & lay[i].bs) {
      onRemoveLayer(lay[i]);
      } else {
      if(ret!=i)
        lay[ret] = lay[i];
      ret++;
      }
    }
  if(ret!=lay.size()) {
    lay.resize(ret);
    updateLayerCache();
    }
  }

void Pose::stopAllAnim() {
  if(lay.empty())
    return;
  for(auto& i:lay)
    onRemoveLayer(i);
  lay.clear();
  updateLayerCache();
  }

void Pose::processLayers(AnimationSolver& solver, uint64_t tickCount) {
  if(hasTransitions==0)
    return;

  size_t ret    = 0;
  bool   doSort = false;
  for(size_t i=0; i<lay.size(); ++i) {
    auto& l = lay[i];
    if(isTransitionSeq(l.seq) && l.seq->isFinished(layerTime(l,tickCount),l.sAnim,combo.len(),useXsomaSidecars)) {
      auto next = solveNext(solver,l);
      if(next!=l.seq) {
        needToUpdate = true;
        onRemoveLayer(l,LogicalInput::Cause::Natural,tickCount);

        if(next!=nullptr) {
          if(l.seq==rotation)
            rotation = next;
          doSort  = l.seq->layer!=next->layer;
          auto bs = (l.bs & BS_MAX);
          // WA for:
          // 1. for swampshark, "T_STUMBLEB" has next animationn: "S_FISTRUN"
          // 2. for some of jump-back animnations, also 'next' is not empty
          if(bs==BS_STUMBLE || bs==BS_PARADE)
            l.bs = BS_NONE;
          l.seq   = next;
          l.sAnim = tickCount;
          l.sOrigin = tickCount;
          onAddLayer(l,LogicalInput::Cause::Natural,tickCount);
          ret++;
          }
        continue;
        }
      }
    if(ret!=i)
      lay[ret] = lay[i];
    ret++;
    }
  lay.resize(ret);

  if(doSort) {
    std::sort(lay.begin(),lay.end(),[](const Layer& a,const Layer& b){
      return a.seq->layer<b.seq->layer;
      });
    }
  updateLayerCache();
  }

const Animation::Sequence* Pose::solveNext(const AnimationSolver &solver, const Layer& lay) {
  auto sq = lay.seq;

  if(lay.seq->layer!=21 && (lay.bs & BS_ITEMINTERACT)==BS_ITEMINTERACT && itemUseSt!=itemUseDestSt) {
    int sA = itemUseSt, sB = itemUseSt, nextState = 0;
    if(itemUseSt<itemUseDestSt) {
      sB++;
      nextState = itemUseSt+1;
      } else {
      sB--;
      nextState = itemUseSt-1;
      }
    char scheme[64]={};
    sq->schemeName(scheme);

    const Animation::Sequence* ret = nullptr;
    if(itemUseSt>itemUseDestSt) {
      string_frm T_ID_SX_2_STAND("T_",scheme,"_S",itemUseSt,"_2_STAND");
      ret = solver.solveFrm(T_ID_SX_2_STAND);
      }

    if(ret==nullptr) {
      string_frm T_ID_Sa_2_Sb("T_",scheme,"_S",sA,"_2_S",sB);
      ret = solver.solveFrm(T_ID_Sa_2_Sb);
      }

    if(ret==nullptr && itemUseDestSt>=0)
      return sq;
    itemUseSt = nextState;
    return ret;
    }

  if(sq==rotation)
    return sq;

  return solver.solveNext(*sq);
  }

void Pose::addLayer(const Animation::Sequence *seq, BodyState bs, uint8_t comb, uint64_t tickCount) {
  if(seq==nullptr)
    return;
  Layer l;
  l.seq   = seq;
  l.sAnim = tickCount;
  l.sOrigin = tickCount;
  l.bs    = bs;
  l.comb  = comb;
  lay.push_back(l);
  onAddLayer(lay.back());
  std::sort(lay.begin(),lay.end(),[](const Layer& a,const Layer& b){
    return a.seq->layer<b.seq->layer;
    });
  updateLayerCache();
  }

void Pose::onAddLayer(Pose::Layer& l, LogicalInput::Cause cause, uint64_t at) {
  if(samplePins) {
    const auto* seq = l.sampleSequence();
    if(seq->data && !(useXsomaSidecars && seq->xsoma))
      seq->data->prefetch();
    }
  l.speed     = speedOf(l.seq);
  l.stopFrom  = 0; // a new animation is not held by the last one's hit stop
  l.catchFrom = 0;
  if(hasLayerEvents(l))
    hasEvents++;
  if(hasLayerNonGroundEvents(l))
    hasNonGroundEvents++;
  if(l.seq->isFly())
    isFlyCombined++;
  if(isTransitionSeq(l.seq))
    hasTransitions++;
  if(l.seq!=nullptr && (l.seq->data!=nullptr || (useXsomaSidecars && l.seq->xsoma!=nullptr)) && !seqData(l.seq).pfx.empty())
    hasPfx++;
  needToUpdate = true;
  pendingLayerPose = true;
  recordLogicalInput(LogicalInput::Kind::LayerSet,&l,at==uint64_t(-1) ? l.sOrigin : at,cause);
  }

void Pose::onRemoveLayer(const Pose::Layer &l, LogicalInput::Cause cause, uint64_t at) {
  recordLogicalInput(LogicalInput::Kind::LayerRemove,&l,at==uint64_t(-1) ? lastUpdate : at,cause);
  if(l.seq==rotation)
    rotation=nullptr;
  if(hasLayerEvents(l))
    hasEvents--;
  if(hasLayerNonGroundEvents(l))
    hasNonGroundEvents--;
  if(isTransitionSeq(l.seq) && hasTransitions>0)
    hasTransitions--;
  if(l.seq->isFly())
    isFlyCombined--;
  if(l.seq!=nullptr && (l.seq->data!=nullptr || (useXsomaSidecars && l.seq->xsoma!=nullptr)) && !seqData(l.seq).pfx.empty() && hasPfx>0)
    hasPfx--;
  // the layers under it take the bones back (AnimBlend sees the switch): even a still one
  needToUpdate = true;
  pendingLayerPose = true;
  }

void Pose::recordLogicalInput(LogicalInput::Kind kind, const Layer* layer, uint64_t at,
                              LogicalInput::Cause cause, uint64_t until) {
  if(!logicalInputEnabled)
    return;
  auto& q = logicalInputQueue.ensure();
  q.emplace_back();
  auto& input = q.back();
  input.kind=kind;
  input.cause=cause;
  input.at=at;
  input.until=until;
  input.combo=combo.len();
  if(layer!=nullptr) {
    input.sequence=layer->seq;
    input.start=layer->sAnim;
    input.origin=layer->sOrigin;
    input.speed=layer->speed;
    input.state=layer->bs;
    }
  }

void Pose::recordLogicalWeapon(WeaponState weapon, bool natural) {
  recordLogicalInput(LogicalInput::Kind::Weapon,nullptr,lastUpdate,
                     natural ? LogicalInput::Cause::Natural : LogicalInput::Cause::Explicit);
  if(logicalInputEnabled && logicalInputQueue)
    logicalInputQueue->back().weapon=weapon;
  }

bool Pose::hasLayerEvents(const Pose::Layer& l) const {
  if(l.seq==nullptr || (l.seq->data==nullptr && !(useXsomaSidecars && l.seq->xsoma!=nullptr)))
    return false;
  const auto& d = seqData(l.seq);
  return !d.events.empty() || !d.mmStartAni.empty() || !d.gfx.empty();
  }

bool Pose::hasLayerNonGroundEvents(const Pose::Layer& l) const {
  if(l.seq==nullptr || (l.seq->data==nullptr && !(useXsomaSidecars && l.seq->xsoma!=nullptr)))
    return false;
  const auto& d = seqData(l.seq);
  return !d.events.empty() || !d.mmStartAni.empty();
  }

void Pose::processSfx(AnimationGroundSound &npc, uint64_t tickCount, uint64_t notBefore) {
  const auto from = std::max(lastUpdate,std::min(notBefore,tickCount));
  for(auto& i:lay)
    i.seq->processSfx(layerTime(i,from),i.sAnim,layerTime(i,tickCount),&npc,nullptr,useXsomaSidecars);
  }

void Pose::processSfx(AnimationSound& mob, uint64_t tickCount) {
  for(auto& i:lay)
    i.seq->processSfx(layerTime(i,lastUpdate),i.sAnim,layerTime(i,tickCount),nullptr,&mob,useXsomaSidecars);
  }

void Pose::processPfx(AnimationPfx& world, uint64_t tickCount) {
  if(hasPfx==0)
    return;
  for(auto& i:lay)
    i.seq->processPfx(layerTime(i,lastUpdate),i.sAnim,layerTime(i,tickCount),world,useXsomaSidecars);
  }

bool Pose::processEvents(uint64_t &barrier, uint64_t now, Animation::EvCount &ev, const LogicEventObserver* logic) const {
  if(hasEvents==0) {
    barrier=now;
    return false;
    }

  for(auto& i:lay) {
    if(logic!=nullptr && logic->fired!=nullptr) {
      struct Context { const LogicEventObserver* logic; const Layer* layer; uint64_t now; } context{logic,&i,now};
      Animation::LogicEventObserver observer;
      observer.context=&context;
      observer.fired=[](void* opaque, const Animation::LogicEvent& event) {
        const auto& ctx=*static_cast<Context*>(opaque);
        ctx.logic->fired(ctx.logic->context,ctx.layer->seq,ctx.layer->sOrigin,event,ctx.now);
        };
      i.seq->processEvents(layerTime(i,barrier),i.sAnim,layerTime(i,now),ev,&observer,useXsomaSidecars);
      } else {
      i.seq->processEvents(layerTime(i,barrier),i.sAnim,layerTime(i,now),ev,nullptr,useXsomaSidecars);
      }
    }
  barrier=now;
  return ev.any();
  }

bool Pose::isDefParWindow(uint64_t tickCount) const {
  for(auto& i:lay)
    if(i.seq->isDefParWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
  return false;
  }

bool Pose::isDefWindow(uint64_t tickCount) const {
  for(auto& i:lay)
    if(i.seq->isDefWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
  return false;
  }

bool Pose::isDefence(uint64_t tickCount) const {
  for(auto& i:lay) {
    if(i.bs==BS_PARADE && i.seq->isDefWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
    }
  return false;
  }

Pose::CombatLayer Pose::logicalLayer(size_t index) const {
  const auto& layer=lay[index];
  return {layer.seq,layer.sAnim,layer.sOrigin,0,layer.speed,layer.comb,layer.bs};
  }

auto Pose::combatLayers(uint64_t tickCount) const -> std::vector<CombatLayer> {
  std::vector<CombatLayer> result;
  result.reserve(lay.size());
  for(const auto& i:lay)
    result.push_back({i.seq,i.sAnim,i.sOrigin,layerTime(i,tickCount),i.speed,i.comb,i.bs});
  return result;
  }

Pose::CombatLayer Pose::combatLayer(size_t index, uint64_t tickCount) const {
  if(index>=lay.size())
    return {};
  const auto& i = lay[index];
  return {i.seq,i.sAnim,i.sOrigin,layerTime(i,tickCount),i.speed,i.comb,i.bs};
  }

auto Pose::nextMeleeContact(uint64_t tickCount) const -> std::optional<MeleeContact> {
  std::optional<MeleeContact> result;
  for(const auto& layer:lay) {
    if(!layer.seq->isAttackAnim())
      continue;
    const auto& data = seqData(layer.seq);
    const auto played = layerTime(layer,tickCount)-layer.sAnim;
    const uint64_t segmentStart = combo.len()>0 && combo.len()<=data.defHitEnd.size() ? data.defHitEnd[combo.len()-1] : 0;
    const auto segmentEnd = uint64_t(layer.seq->atkTotalTime(combo.len(),useXsomaSidecars));
    for(const auto& event:data.events) {
      if(event.type!=asset::MdsEventType::OPTIMAL_FRAME)
        continue;
      for(const auto frame:event.frames) {
        const auto at = uint64_t(float(data.optimalFrame(frame))*1000.f/data.fpsRate);
        if(at<played || at<segmentStart || at>segmentEnd)
          continue;
        auto projected = layer;
        uint64_t contact = projected.sAnim+uint64_t(std::ceil(double(at)/double(projected.speed)));
        if(stopUntil!=0 && projected.stopFrom>0.f && projected.speed<projected.stopFrom && contact>stopUntil) {
          // Project endHitStop on a copy: the hold is followed by the same bounded catch-up.
          const auto resume = std::max(tickCount,stopUntil);
          const float base = projected.stopFrom;
          float speed = base;
          if(!isLoopSeq(projected.seq)) {
            const double held = double(layerTime(projected,resume)-projected.sAnim);
            const double due = double(resume>projected.dueStart ? resume-projected.dueStart : 0)*double(base);
            const double end = double(projected.seq->atkTotalTime(combo.len(),useXsomaSidecars));
            if(due>held && end>held) {
              const double left = std::max((end-due)/double(base),(end-held)/(1.5*double(base)));
              speed = float((end-held)/left);
              }
            }
          rebaseLayer(projected,speed,resume);
          contact = projected.sAnim+uint64_t(std::ceil(double(at)/double(projected.speed)));
          }
        contact = std::max(tickCount,contact);
        if(!result || contact<result->contact)
          result = MeleeContact{layer.seq,layer.sOrigin,contact};
        }
      }
    }
  return result;
  }

bool Pose::isJumpBack(uint64_t tickCount) const {
  for(auto& i:lay) {
    if(i.bs==BS_PARADE && seqData(i.seq).defWindow.empty())
      return true;
    if(i.bs==BS_PARADE && i.seq->isDefWindow(layerTime(i,tickCount)-i.sAnim,useXsomaSidecars))
      return true;
    }
  return false;
  }

bool Pose::isJumpAnim() const {
  for(auto& i:lay) {
    if(i.bs!=BS_JUMP || !isTransitionSeq(i.seq))
      continue;
    return true;
    }
  return false;
  }

bool Pose::isPrehit(uint64_t now) const {
  for(auto& i:lay)
    if(i.seq->isPrehit(i.sAnim,layerTime(i,now),useXsomaSidecars))
      return true;
  return false;
  }

const Animation::Sequence* Pose::continueCombo(const AnimationSolver &solver, const Animation::Sequence *sq,
                                               BodyState bs, uint64_t tickCount) {
  if(sq==nullptr)
    return nullptr;

  Layer* prev = nullptr;
  for(auto& i:lay)
    if(i.seq->layer==sq->layer) {
      prev = &i;
      break;
      }

  if(prev==nullptr) {
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return nullptr;
    }

  auto&    d     = seqData(prev->seq);
  uint64_t t     = layerTime(*prev,tickCount)-prev->sAnim;
  size_t   id    = combo.len()*2;

  if(0==d.defWindow.size() || 0==d.defHitEnd.size()) {
    if(!startAnim(solver,sq,prev->comb,bs,Pose::NoHint,tickCount))
      return nullptr;
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return sq;
    }

  if(seqData(sq).defHitEnd.size()==0) {
    // hit -> block
    startAnim(solver,sq,prev->comb,bs,Pose::Force,tickCount);
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return sq;
    }

  if(id+1>=d.defWindow.size()) {
    combo.setBreak();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return nullptr;
    }

  if(!(d.defWindow[id+0]<t && t<=d.defWindow[id+1])) {
    if(prev->seq->name==sq->name && seqData(sq).defHitEnd.size()>0) {
      combo.setBreak();
      recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
      }
    return nullptr;
    }

  if(combo.isBreak())
    return nullptr;

  if(prev->seq->name!=sq->name) {
    startAnim(solver,sq,prev->comb,bs,Pose::Force,tickCount);
    combo = ComboState();
    recordLogicalInput(LogicalInput::Kind::Combo,nullptr,tickCount);
    return sq;
    }

  if(combo.len()<d.defHitEnd.size()) {
    // the next blow of the combo is no longer held by the last one's hit stop; it goes on from the
    // hit end at the layer's own pace
    if(prev->stopFrom>0.f)
      prev->speed = prev->stopFrom;
    else if(prev->catchFrom>0.f)
      prev->speed = prev->catchFrom;
    prev->stopFrom = prev->catchFrom = 0;
    const uint64_t back = uint64_t(double(d.defHitEnd[combo.len()])/double(prev->speed));
    prev->sAnim = prev->sOrigin = tickCount - std::min(tickCount,back);
    }
  combo.incLen();
  recordLogicalInput(LogicalInput::Kind::Combo,prev,tickCount);
  return prev->seq;
  }

uint16_t Pose::comboLength() const {
  return combo.len();
  }

uint64_t Pose::layerTime(const Layer& l, uint64_t t) {
  if(l.speed==1.f || t<=l.sAnim)
    return t;
  return l.sAnim + uint64_t(double(t-l.sAnim)*double(l.speed));
  }

float Pose::speedOf(const Animation::Sequence* seq) const {
  if(seq==nullptr || !speeds)
    return 1;
  for(auto& i:*speeds)
    if(i.first==seq->name)
      return i.second;
  return 1;
  }

void Pose::setAnimSpeed(std::string_view name, float k) {
  auto record=[&] {
    if(!logicalInputEnabled) return;
    recordLogicalInput(LogicalInput::Kind::Speed,nullptr,lastUpdate);
    if(logicalInputQueue) {
      logicalInputQueue->back().name=name;
      logicalInputQueue->back().speed=k;
      }
    };
  if(!speeds) {
    if(k==1.f)
      return;
    speeds.ensure().emplace_back(std::string(name),k);
    record();
    return;
    }
  auto& vec = *speeds;
  for(size_t i=0; i<vec.size(); ++i)
    if(vec[i].first==name) {
      if(vec[i].second!=k)
        record();
      if(k==1.f)
        vec.erase(vec.begin()+ptrdiff_t(i)); else
        vec[i].second = k;
      return;
      }
  if(k!=1.f) {
    vec.emplace_back(std::string(name),k);
    record();
    }
  }

void Pose::setLayerSpeed(const Animation::Sequence* seq, float k, uint64_t now) {
  for(auto& l:lay)
    if(l.seq==seq && k>0.f) {
      // a layer started this very tick takes the pace from its start
      if(now>l.sAnim) {
        const double played = double(layerTime(l,now)-l.sAnim);
        l.sAnim = now-uint64_t(played/double(k));
        }
      l.speed = k;
      l.catchFrom = 0; // a speed set on purpose; a hit stop under way still keeps it (endHitStop)
      recordLogicalInput(LogicalInput::Kind::Speed,&l,now);
      }
  }

bool Pose::rebaseLayer(Layer& l, float k, uint64_t at) {
  if(k<=0.f)
    return false;
  if(at<=l.sAnim) {
    l.speed = k;
    return true;
    }
  const double played = double(layerTime(l,at)-l.sAnim);
  const double back   = played/double(k);
  if(back>=double(at))
    return false; // the start would fall before the game's: the layer keeps its pace
  l.sAnim = at-uint64_t(back);
  l.speed = k;
  return true;
  }

void Pose::hitStop(uint64_t until, float k) {
  // from the last shown frame: the time up to it is played and its events are given, none twice
  for(auto& l:lay) {
    if(l.stopFrom==0.f) {
      // one still making up an earlier stop keeps that one's schedule
      l.stopFrom = l.catchFrom>0.f ? l.catchFrom : l.speed;
      if(l.catchFrom==0.f)
        l.dueStart = l.sAnim;
      }
    if(!rebaseLayer(l,l.stopFrom*k,lastUpdate))
      l.stopFrom = 0;
    recordLogicalInput(LogicalInput::Kind::HitStop,&l,lastUpdate,
                       LogicalInput::Cause::Explicit,std::max(stopUntil,until));
    }
  stopUntil = std::max(stopUntil,until);
  }

void Pose::endHitStop() {
  for(auto& l:lay) {
    // a speed set meanwhile (setLayerSpeed) stays
    if(l.stopFrom>0.f && l.speed<l.stopFrom) {
      // The hold is a loan: the rest of a one-off animation plays faster and ends when it would have
      // without it (at most 1.5 times as fast), so the fighter's next move comes on time. A held
      // attacker otherwise struck its next blow ~0.2 s late, after the struck one had raised its guard
      const float base = l.stopFrom;
      float       k    = base;
      if(!isLoopSeq(l.seq)) {
        const double played = double(layerTime(l,lastUpdate))-double(l.sAnim);
        const double due    = double(lastUpdate>l.dueStart ? lastUpdate-l.dueStart : 0)*double(base);
        const double end    = double(l.seq->atkTotalTime(combo.len(),useXsomaSidecars));
        if(due>played && end>played) {
          const double left = std::max((end-due)/double(base),(end-played)/(1.5*double(base)));
          k = float((end-played)/left);
          }
        }
      if(rebaseLayer(l,k,lastUpdate))
        l.catchFrom = k>base ? base : 0.f;
      }
    l.stopFrom = 0;
    recordLogicalInput(LogicalInput::Kind::HitStopEnd,&l,lastUpdate);
    }
  stopUntil = 0;
  }

void Pose::setAnimRotate(const AnimationSolver &solver, WalkBit walkMode, uint64_t tickCount, WeaponState fightMode, AnimationSolver::TurnType turn, int dir) {
  const Animation::Sequence *sq = nullptr;
  if(dir==0) {
    if(rotation!=nullptr) {
      if(stopAnim(rotation->name))
        rotation = nullptr;
      }
    return;
    }
  if(bodyState()!=BS_STAND)
    return;

  enum AnimationSolver::Anim ani;
  if(turn==AnimationSolver::TurnType::Whirl) {
    ani = (dir<0)?AnimationSolver::Anim::WhirlL:AnimationSolver::Anim::WhirlR;
    } else {
    ani = (dir<0)?AnimationSolver::Anim::RotL:AnimationSolver::Anim::RotR;
    }

  sq = solver.solveAnim(ani,fightMode,walkMode,*this);
  if(rotation!=nullptr) {
    if(sq!=nullptr && rotation->name==sq->name)
      return;
    if(!stopAnim(rotation->name))
      return;
    }
  if(sq==nullptr)
    return;
  if(startAnim(solver,sq,0,BS_FLAG_FREEHANDS,Pose::NoHint,tickCount)) {
    rotation = sq;
    return;
    }
  }

const Animation::Sequence* Pose::setAnimItem(const AnimationSolver &solver, uint64_t tickCount, std::string_view scheme, int state) {
  string_frm T_ID_STAND_2_S0("T_",scheme,"_STAND_2_S0");
  const Animation::Sequence *sq = solver.solveFrm(T_ID_STAND_2_S0);
  if(startAnim(solver,sq,0,BS_ITEMINTERACT,Pose::NoHint,tickCount)) {
    itemUseSt     = 0;
    itemUseDestSt = state;
    return sq;
    }
  return nullptr;
  }

bool Pose::stopItemStateAnim(const AnimationSolver& solver, uint64_t tickCount) {
  if(itemUseSt<0)
    return true;
  itemUseDestSt = -1;
  for(auto& i:lay)
    if(i.bs==BS_ITEMINTERACT) {
      auto next = solveNext(solver,i);
      if(next==nullptr)
        continue;
      onRemoveLayer(i,LogicalInput::Cause::Explicit,tickCount);
      i.seq   = next;
      i.sAnim = tickCount;
      i.sOrigin = tickCount;
      onAddLayer(i,LogicalInput::Cause::Explicit,tickCount);
      }
  updateLayerCache();
  return true;
  }

void Pose::interruptItemUse() {
  bool removed = false;
  for(size_t i=0;i<lay.size();) {
    if(lay[i].bs==BS_ITEMINTERACT) {
      onRemoveLayer(lay[i]);
      lay.erase(lay.begin()+std::ptrdiff_t(i));
      removed = true;
      } else {
      ++i;
      }
    }
  if(removed)
    updateLayerCache();
  itemUseSt = itemUseDestSt = -1;
  }
