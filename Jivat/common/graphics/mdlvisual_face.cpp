#include "mdlvisual.h"
#include "mdlvisual_internal.h"

#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/lipsynctrack.h"
#include "graphics/mesh/skeleton.h"
#include "world/objects/npc.h"
#include "world/world.h"

#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

using namespace Tempest;
using namespace MdlVisualInternal;

bool MdlVisual::eyesInHead(Vec3& at) const {
  if(!faceState)
    return false;
  const auto* e = faceState->face.eyes();
  if(e==nullptr || skeleton==nullptr || head.boneId!=skeleton->BIP01_HEAD)
    return false;
  // the head bone: x up, y across, z forward (the frame of a head's vertices)
  at = (e->eye[0].center + e->eye[1].center)*0.5f;
  return true;
  }

Vec3 MdlVisual::mapEyes() const {
  if(skeleton==nullptr)
    return mapHeadBone();
  const size_t bone = skeleton->BIP01_HEAD;
  if(bone==size_t(-1) || bone>=skInst->boneCount())
    return mapHeadBone();
  Vec3 at = Vec3(EyesUp,0,0);
  eyesInHead(at);
  const auto headMat = headMesh()!=nullptr ? uniformHeadFrame(attachMatrix(bone)) : attachMatrix(bone);
  headMat.project(at);
  return at;
  }

namespace {
// The head is held against a gesture's animation (Gaze::Input::steady) this long after the gesture is over, ms: its
// bones blend back to the stance meanwhile, at ease the longest (AnimBlend: 1.875 of the gestures' blend out, 0.4 s)
constexpr uint64_t GestureHeadHold = 900;

// T_DIALOGGESTURE_01..
std::array<char,32> gestureName(uint16_t id) {
  std::array<char,32> name = {};
  std::snprintf(name.data(),name.size(),"T_DIALOGGESTURE_%02d",id);
  return name;
  }
}

MdlVisual::TalkState& MdlVisual::ensureTalk() {
  if(!talkState)
    talkState = std::make_unique<TalkState>();
  return *talkState;
  }

MdlVisual::FaceState& MdlVisual::ensureFace() {
  if(!faceState)
    faceState = std::make_unique<FaceState>();
  return *faceState;
  }

bool MdlVisual::isSpeaking(uint64_t now) const {
  return talkState && talkState->mouth.isSpeaking(now);
  }

void MdlVisual::listen(uint64_t until, TalkGestures::Mood toward) {
  ensureTalk().gestures.listen(until);
  ensureFace().heardMood = toward;
  }

void MdlVisual::stopListening(uint64_t now) {
  if(talkState)
    talkState->gestures.stopListening(now);
  }

void MdlVisual::heard(uint64_t now) {
  ensureTalk().gestures.heard(now);
  }

void MdlVisual::think(uint64_t now, uint64_t until) {
  ensureTalk().gestures.think(now,until);
  }

const FaceProfile* MdlVisual::faceProfile() const {
  return faceState ? faceState->face.faceProfile() : nullptr;
  }

void MdlVisual::setupGestures() {
  // how long each gesture plays; an alias of one before it (Gothic II: 11 is 01) is left out
  const uint16_t count = 11;
  std::vector<uint32_t>                   time(count);
  std::vector<const Animation::AnimData*> seen;
  for(uint16_t i=0; i<count; ++i) {
    auto sq = solver.solveFrm(gestureName(uint16_t(i+1)).data());
    if(sq==nullptr || sq->data==nullptr || std::find(seen.begin(),seen.end(),sq->data.get())!=seen.end())
      continue;
    seen.push_back(sq->data.get());
    time[i] = uint32_t(animTime(sq));
    }
  ensureTalk().gestures.setGestures(std::move(time));
  }

bool MdlVisual::startAnimDialog(Npc &npc) {
  if(TalkGestures::isEnabled()) {
    // the gestures go with the line from now on (updateGestures)
    setupGestures();
    ensureTalk().gestures.lineStart(npc.world().tickCount());
    return true;
    }

  if((npc.bodyState()&BS_FLAG_FREEHANDS)==0 || fgtMode!=WeaponState::NoWeapon)
    return true;
  if(npc.bodyStateMasked()!=BS_STAND)
    return true;

  const uint16_t count = 11;
  const int      id    = std::rand()%count + 1;

  auto& ts = ensureTalk();
  const Animation::Sequence *sq   = solver.solveFrm(gestureName(uint16_t(id)).data());
  const bool                 over = ts.gestureSeq!=nullptr && skInst->isInAnim(ts.gestureSeq);
  if(skInst->startAnim(solver,sq,0,BS_STAND,Pose::NoHint,npc.world().tickCount())) {
    ts.gestureSeq = sq;
    ts.gestures.started(uint8_t(id),over);
    return true;
    }
  return false;
  }

void MdlVisual::updateGestures(Npc& npc, uint64_t dt) {
  const bool probing = &npc==TalkGestures::probeNpc;
  if(skInst==nullptr)
    return;
  if(!talkState && !probing && npc.speechLeft()==0)
    return;
  auto& ts = ensureTalk();
  const uint64_t now    = npc.world().tickCount();
  const bool     voiced = ts.mouth.isSpeaking(now);
  const uint64_t left   = std::max(npc.speechLeft(),ts.mouth.voiceLeft(now));
  if(ts.gestureSeq==nullptr && ts.gestures.isIdle(now) && !probing && !voiced && left==0)
    return;
  const bool playing = ts.gestureSeq!=nullptr && skInst->isInAnim(ts.gestureSeq);
  if(!playing)
    ts.gestureSeq = nullptr;
  const uint32_t syl = ts.mouth.judgedCount();
  const bool     beat = syl!=ts.gestureSyl;
  ts.gestureSyl = syl;

  // the head: Gaze turns it (updateGaze)
  ts.gestures.updateHead(now,dt,voiced || left>0,beat,ts.mouth.judgedDb(),ts.mouth.isLive());
  if(ts.gestures.listenNodCount()!=ts.listenNodsSeen) {
    ts.listenNodsSeen = ts.gestures.listenNodCount();
    listenNod(npc,now,voiced || left>0);
    }

  TalkGestures::Input in;
  in.now      = now;
  // not over an animation of the ai queue (a nod, a shrug the AI server or a script plays)
  in.allowed  = (npc.bodyState()&BS_FLAG_FREEHANDS)!=0 && fgtMode==WeaponState::NoWeapon &&
                npc.bodyStateMasked()==BS_STAND && !npc.isPlayingQueuedAnim();
  in.voiced   = voiced;
  in.left     = left;
  in.speaking = voiced || left>0;
  in.more     = npc.hasOutputQueued();
  in.playing  = playing;
  in.syllable = beat;

  // the head is the gaze's and the voice's while the hands gesture, and until they are back at rest (updateGaze);
  // an animation that took the gesture's place (a nod of the ai queue) has the head at once
  if(playing)
    ts.gestureHead = now + GestureHeadHold;
  else if(!in.allowed)
    ts.gestureHead = std::min(ts.gestureHead,now);
  const auto d = ts.gestures.update(in);
  if(d.act==TalkGestures::Act::Start) {
    auto sq = solver.solveFrm(gestureName(d.gesture).data());
    if(sq!=nullptr && skInst->startAnim(solver,sq,0,BS_STAND,Pose::NoHint,now)) {
      ts.gestureSeq  = sq;
      ts.gestureHead = now + GestureHeadHold;
      }
    }
  else if(d.act==TalkGestures::Act::Stop && ts.gestureSeq!=nullptr) {
    // the voice is over: the hands come to rest; another animation takes the body (in.allowed is off): at once, and
    // the head is that animation's from now on
    skInst->stopAnim(ts.gestureSeq->name,in.allowed && Gaze::holdsGestureHead());
    if(!in.allowed)
      ts.gestureHead = now;
    ts.gestureSeq = nullptr;
    }
  if(probing)
    ts.gestures.probe(TalkGestures::subjectProbe);
  }

void MdlVisual::updateBlink(Npc& npc, uint64_t dt) {
  const bool probing = &npc==EyeBlink::probeNpc;
  // a far face is not seen blinking (and its morph is not worth the upload)
  if(skInst==nullptr || head.view.isEmpty() || (npc.processPolicy()>NpcProcessPolicy::AiNormal && !probing))
    return;
  auto& ts = ensureTalk();
  const uint64_t now = npc.world().tickCount();
  // the head turns elsewhere, or the eyes jump far
  const uint32_t sh  = skInst->gazeIk().shiftCount() + (faceState ? faceState->eyes.bigSaccades() : 0u);

  EyeBlink::Input in;
  in.now      = now;
  in.dt       = dt;
  in.allowed  = !npc.isDown() && (npc.bodyStateMasked() & BS_MAX)!=BS_LIE && faceWeight(npc,"S_EYESCLOSED")<0.1f;
  in.speaking = ts.mouth.isSpeaking(now) || npc.speechLeft()>0;
  in.voice    = ts.mouth.voiceLevel();
  in.shift    = sh!=ts.blinkShift;
  // a frightened face blinks more, a hostile or angry stare less
  in.rate     = 1.f + 0.6f*faceWeight(npc,"S_FRIGHTENED")
                    - 0.3f*std::max(faceWeight(npc,"S_HOSTILE"),faceWeight(npc,"S_ANGRY"));
  ts.blinkShift  = sh;

  uint64_t hold = 0;
  if(ts.blink.update(in,hold)) {
    if(faceState && faceState->face.isActive())
      faceState->face.startAnim("R_EYESBLINK",1,now+hold,now); // a layer of its own: never in place of a face
    else
      head.view.startMMAnim("R_EYESBLINK",1,now+hold,true);  // not in place of a face
    }
  if(probing)
    ts.blink.probe(EyeBlink::subjectProbe);
  }

float MdlVisual::faceWeight(const Npc& npc, std::string_view anim) const {
  if(faceState && faceState->face.isActive())
    return faceState->face.weight(anim,npc.world().tickCount());
  return head.view.morphWeight(anim);
  }

void MdlVisual::startCues(Npc& npc, std::shared_ptr<const SpeechCues::Plan> plan, bool voiced) {
  ensureFace().cues.start(std::move(plan),voiced,npc.world().tickCount());
  }

bool MdlVisual::startCue(Npc& npc, std::string_view name, char side) {
  if(!faceState)
    return false;
  auto& fs = *faceState;
  const auto* profile = fs.face.faceProfile();
  const auto* cue     = profile!=nullptr ? profile->findCue(name) : nullptr;
  if(cue==nullptr)
    return false;
  if(side==0)
    side = SpeechCues::sideOf(SpeechCues::seedOf(name)^(uint32_t(npc.instanceSymbol())*2654435761u)^(fs.cueCount++*40503u));
  const uint64_t now = npc.world().tickCount();
  return playCue(name,cue->side!=0 && side!=cue->side,-1,now,now);
  }

bool MdlVisual::playCue(std::string_view name, bool mirror, float hold, uint64_t at, uint64_t now) {
  if(!faceState)
    return false;
  auto& fs = *faceState;
  if(!fs.face.startCue(name,mirror,hold,at,now))
    return false;
  if(const auto* cue = fs.face.faceProfile()->findCue(name); cue!=nullptr && cue->look.has_value())
    fs.eyes.startCue(*cue,mirror,std::min(at,now));
  return true;
  }

float MdlVisual::cueWeight(const Npc& npc, std::string_view name) const {
  if(!faceState)
    return 0.f;
  const uint64_t now = npc.world().tickCount();
  return std::max(faceState->face.cueWeight(name,now),faceState->eyes.cueWeight(name,now));
  }

bool MdlVisual::startLeak(Npc& npc, std::string_view felt, bool lower) {
  if(!faceState)
    return false;
  auto& fs = *faceState;
  const auto* profile = fs.face.faceProfile();
  if(profile==nullptr || profile->findLeak(felt,lower)==nullptr)
    return false;
  // a line of its own without a voice: the leak now (its word 0.1 s on), the liar's blinks in the time after
  auto plan = std::make_shared<SpeechCues::Plan>("leak");
  plan->leak     = SpeechCues::Plan::Leak{std::string(felt),lower,0};
  plan->silentMs = ManualLeakMs;
  plan->seed     = SpeechCues::seedOf(felt)^(uint32_t(npc.instanceSymbol())*2654435761u)^(fs.cueCount++*40503u);
  plan->setWord(0,float(SpeechCues::UpperLeadMs)/1000.f,0.5f);
  fs.cues.start(std::move(plan),false,npc.world().tickCount());
  return true;
  }

float MdlVisual::leakWeight(const Npc& npc) const {
  return faceState ? faceState->face.leakWeight(npc.world().tickCount()) : 0.f;
  }

void MdlVisual::updateEyes(Npc& npc, uint64_t now) {
  if(!faceState || !faceState->eyes.isActive() || skInst==nullptr || head.boneId>=skInst->boneCount())
    return;
  auto& fs = *faceState;
  Eyes::Input in;
  in.now      = now;
  in.head     = headMesh()!=nullptr ? uniformHeadFrame(attachMatrix(head.boneId)) : attachMatrix(head.boneId);
  in.target   = fs.lookSource!=Gaze::Source::None;
  in.at       = fs.lookAt;
  // Gaze aims the head at one's head bone, the eyes go to its eyes (the bone is at the neck)
  const Npc* whom = nullptr;
  Vec3       at;
  if(in.target && npc.gazeTarget(at,&whom)==fs.lookSource && whom!=nullptr)
    in.at = whom->mapEyes();
  in.talk     = fs.lookSource==Gaze::Source::Talk;
  in.speaking = (talkState && talkState->mouth.isSpeaking(now)) || npc.speechLeft()>0;
  in.left     = std::max(npc.speechLeft(),talkState ? talkState->mouth.voiceLeft(now) : uint64_t(0));
  // thinking: the eyes go all the way aside (the head a part of it, updateGaze)
  if(talkState) {
    const auto& as = talkState->gestures.eyesAside();
    in.aside    = in.talk && as.weight>=0.5f;
    in.asideAt  = asidePoint(mapEyes(),in.at,as.yaw,as.pitch);
    }
  fs.eyes.update(in);
  fs.face.setEyes(fs.eyes.turn(0),fs.eyes.turn(1));
  }

bool MdlVisual::updatesFace(const Npc& npc) const {
  return (faceState && (faceState->face.isActive() || faceState->face.hasSkin())) || &npc==Eyes::probeNpc;
  }

void MdlVisual::updateFace(Npc& npc) {
  const bool hasProfile = faceState && faceState->face.isActive();
  const bool hasSkin    = faceState && faceState->face.hasSkin();
  if(!hasProfile && !hasSkin) {
    if(&npc==Eyes::probeNpc)
      Eyes::subjectProbe = Eyes::Probe();
    return;
    }
  auto& fs = *faceState;
  const bool     probing = &npc==FaceRig::probeNpc;
  const uint64_t now     = npc.world().tickCount();
  if(hasProfile) {
    // the gestures of the line, far too: a face seen again shows them as they go
    fs.cueStarts.clear();
    fs.cues.update(*fs.face.faceProfile(),now,talkState ? talkState->blink.lastBlink() : uint64_t(0),fs.cueStarts);
    updateBrows(npc,now,probing);
    for(auto& s:fs.cueStarts.cues)
      playCue(s.name,s.mirror,s.hold,s.at,now);
    // a lie: the leak of the felt emotion, the liar's blinks (ordinary ones keep away from them), a smile put on
    if(fs.cueStarts.leak)
      fs.face.startLeak(fs.cueStarts.leakFelt,fs.cueStarts.leakLower,fs.cueStarts.leakAt,now);
    if(!fs.cueStarts.reserve.empty()) {
      auto& bl = ensureTalk().blink;
      for(auto r:fs.cueStarts.reserve)
        bl.reserve(r);
      }
    for(uint32_t i=0; i<fs.cueStarts.blinks && EyeBlink::isEnabled(); ++i)
      fs.face.startAnim("R_EYESBLINK",1,now+SpeechCues::LiarBlinkHold,now);
    fs.face.setPosed(fs.cueStarts.posed,now);
    }
  // a far face keeps its last expression and stops blinking/eyes, while neck skinning still tracks the live body pose
  const bool near = npc.processPolicy()<=NpcProcessPolicy::AiNormal || probing;
  if(!head.view.isEmpty() && ((hasProfile && near) || hasSkin)) {
    if(hasSkin && skInst!=nullptr && head.boneId<skInst->boneCount()) {
      const Matrix4x4 headMat = headMesh()!=nullptr ? uniformHeadFrame(attachMatrix(head.boneId)) : attachMatrix(head.boneId);
      size_t palCount = 0;
      const Matrix4x4* pal = skinPalette(palCount);
      if(pal!=nullptr && palCount>0)
        fs.face.setSkinPose(headMat,pal,palCount);
      }
    FaceRig::Result r = FaceRig::Result::Same;
    if(hasProfile && near) {
      updateEyes(npc,now);
      fs.voiceFace.play(fs.face,now);
      r = fs.face.update(now);
      } else {
      r = fs.face.updateSkinOnly();
      }
    if(r!=FaceRig::Result::Same) {
      const auto start = std::chrono::steady_clock::now();
      if(r==FaceRig::Result::Deformed) {
        head.view.setPartDeformation(fs.face.deformation(),fs.face.changed().first,fs.face.changed().second);
        head.view.setWrinkles(fs.face.wrinkleWeights());
        if(groomRig)
          groomRig->hairV2.view.setSkinDeformation(fs.face.restPositions(),fs.face.logicalPositions());
        } else {
        head.view.setDeformation({});
        head.view.setWrinkles({});
        if(groomRig)
          groomRig->hairV2.view.clearSkinDeformation();
        }
      fs.faceUploadUs = float(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count());
      }
    }
  if(probing && hasProfile) {
    fs.face.probe(FaceRig::subjectProbe,now);
    FaceRig::subjectProbe.uploadUs    = fs.faceUploadUs;
    FaceRig::subjectProbe.accents     = uint32_t(fs.voiceBrows.accents().size());
    FaceRig::subjectProbe.browMoves   = fs.voiceBrows.moves();
    FaceRig::subjectProbe.listenNods  = fs.listenFace.nods();
    FaceRig::subjectProbe.listenFaces = fs.listenFace.faces();
    }
  if(&npc==Eyes::probeNpc) {
    if(hasProfile)
      fs.eyes.probe(Eyes::subjectProbe);
    else
      Eyes::subjectProbe = Eyes::Probe();
    }
  }

void MdlVisual::startMMAnim(Npc& npc, std::string_view anim, std::string_view bone) {
  auto* bowMesh = bow.view ? &bow.view->view() : nullptr;
  const std::pair<MeshObjects::Mesh*,std::string_view> mesh[] = {
    {&head.view,head.bone},
    {sword.view ? &sword.view->view() : nullptr,sword.bone},
    {shield.view ? &shield.view->view() : nullptr,shield.bone},
    {bowMesh,bow.bone},
    {(aux && aux->ammunition.view) ? &aux->ammunition.view->view() : nullptr, aux ? aux->ammunition.bone : std::string_view{}},
    {(aux && aux->stateItm.view) ? &aux->stateItm.view->view() : nullptr, aux ? aux->stateItm.bone : std::string_view{}},
    };
  for(auto& [view,at]:mesh) {
    if(view==nullptr || (at!=bone && !bone.empty()))
      continue;
    const bool isBow = view==bowMesh;
    // the string drawn by hand: the animation does not draw it; held by hand, the bow lets it go straight
    if(isBow && skInst->bowDrawIk().string()>=0.f)
      continue;
    if(isBow && anim==BowLoose && looseAt>0 && npc.world().tickCount()<looseAt+LooseLate)
      continue;
    if(isBow && anim==BowLoose && skInst->bowDrawIk().aligned()>0.5f) {
      view->startMMAnim(BowDraw::StringLoose,1,uint64_t(-1));
      continue;
      }
    if(view==&head.view && faceState && faceState->face.isActive()) {
      faceState->face.startAnim(anim,1,uint64_t(-1),npc.world().tickCount());
      continue;
      }
    view->startMMAnim(anim,1,uint64_t(-1));
    }
  }

void MdlVisual::startFaceAnim(Npc& npc, std::string_view anim, float intensity, uint64_t duration) {
  // a voiced line moves the mouth itself: no talk loop over it
  if(anim=="VISEME" && duration!=0 && talkState && talkState->mouth.isSpeaking(npc.world().tickCount()))
    return;
  if(duration!=uint64_t(-1) && duration!=0)
    duration += npc.world().tickCount();
  if(faceState && faceState->face.isActive())
    faceState->face.startAnim(anim,intensity,duration,npc.world().tickCount()); else
    head.view.startMMAnim(anim,intensity,duration);
  }

void MdlVisual::startSpeech(Npc& npc, std::shared_ptr<LipSync::Track> voice) {
  if(voice==nullptr)
    return;
  auto& ts = ensureTalk();
  auto& fs = ensureFace();
  // the mouth shapes of the head: a head without them gets the talk loop
  std::vector<float> shapes;
  if(fs.face.isActive())
    shapes = fs.face.strength("VISEME");
  else if(auto proto = head.view.protoMesh())
    for(auto& m:proto->morph)
      if(m.name=="VISEME") {
        shapes = m.strength;
        break;
        }
  ts.mouth.setShapes(std::move(shapes));
  const uint64_t now = npc.world().tickCount();
  fs.cues.voice(voice,now);
  // the brows on the accents: by the seed of the npc and the line (the mood goes by the line, setTalkMood)
  fs.voiceOwnBrows = SpeechBrows::isEnabled() && fs.face.isActive() && fs.face.faceProfile()->brows.has_value();
  if(fs.voiceOwnBrows)
    fs.voiceBrows.start(voice,SpeechCues::seedOf(voice->name())^(uint32_t(npc.instanceSymbol())*2654435761u),now); else
    fs.voiceBrows.stop();
  fs.voiceNow = voice;  // its accents for the one it says it to (voiceAccents)
  fs.voiceAt  = now;
  fs.heardBrows.stop();
  fs.heardRule.reset();
  fs.accentsLogged = 0;
  // the face from the voice: the track of its line (say_face), or of a file next to the head for a voice of the game
  std::string tracks;
  if(fs.face.isActive() && fs.face.faceProfile()->speech.has_value())
    if(const auto* proto = head.view.protoMesh())
      tracks = std::filesystem::path(proto->fname).parent_path().string();
  fs.voiceFace.start(voice,tracks,now);
  if(&npc==FaceRig::probeNpc && fs.face.isActive())
    Log::i("[face] voice ",npc.displayName(),": ",voice->name()," ",voice->durationMs()," ms",
           voice->isFinished() ? "" : " (streaming)",SpeechBrows::isEnabled() ? "" : ", brows off",
           fs.voiceFace.current()!=nullptr ? ", face track "+std::to_string(fs.voiceFace.current()->frames)+" frames"+
             (fs.voiceFace.current()->emotion.empty() ? std::string() : " "+fs.voiceFace.current()->emotion) : std::string());
  ts.mouth.start(std::move(voice),now);
  }

void MdlVisual::stopSpeech(uint64_t now) {
  if(talkState)
    talkState->mouth.stop();
  if(faceState) {
    faceState->voiceBrows.stop();
    faceState->voiceFace.stop(now);
    faceState->voiceNow = nullptr;
    }
  }

void MdlVisual::setFaceTrack(std::shared_ptr<const SpeechFace::Track> track, std::string_view line) {
  ensureFace().voiceFace.setTrack(std::move(track),line);
  }

void MdlVisual::setTalkMood(std::string_view mood, std::string_view line, uint64_t holdUntil) {
  const auto m = TalkGestures::moodOf(mood);
  auto& fs = ensureFace();
  fs.lineMood      = m;
  fs.lineMoodUntil = holdUntil;
  ensureTalk().gestures.setMood(m);
  fs.voiceBrows.setMood(m,line);
  }

void MdlVisual::updateBrows(Npc& npc, uint64_t now, bool probing) {
  if(!faceState)
    return;
  auto& fs = *faceState;
  const auto* profile = fs.face.faceProfile();
  if(profile==nullptr || !profile->brows.has_value())
    return;
  // an angry or hostile line lowers the brows on its accents
  fs.voiceBrows.play(fs.face,now);
  if(!probing)
    return;
  // the accents of the watched one's line, as they are found
  const auto& found = fs.voiceBrows.accents();
  for(; fs.accentsLogged<found.size(); ++fs.accentsLogged) {
    const auto& a = found[fs.accentsLogged];
    char buf[96];
    std::snprintf(buf,sizeof(buf),"%lld ms, rise %.1f st, loud %.2f: %s",(long long)a.ms,double(a.rise),double(a.loud),
                  a.moves ? (fs.voiceBrows.lowered() ? "down" : "up") : "skip");
    Log::i("[face] accent ",npc.displayName(),": ",buf);
    }
  }

bool MdlVisual::needsFarFaceTick(const Npc& npc, uint64_t now) const {
  return (talkState && (talkState->mouth.needsUpdate() || talkState->gestureSeq!=nullptr || !talkState->gestures.isIdle(now))) ||
         &npc==LipSync::probeNpc || &npc==TalkGestures::probeNpc || &npc==EyeBlink::probeNpc;
  }

void MdlVisual::updateMouth(Npc& npc, uint64_t dt) {
  if(!talkState && &npc!=LipSync::probeNpc)
    return;
  auto& ts = ensureTalk();
  LipSync::Shape s;
  if(ts.mouth.update(npc.world().tickCount(),dt,s)) {
    if(faceState && faceState->face.isActive())
      faceState->face.setShape("VISEME",s.frame0,s.frame1,s.alpha,s.intensity,npc.world().tickCount()); else
      head.view.setMMShape("VISEME",s.frame0,s.frame1,s.alpha,s.intensity);
    }
  if(&npc==LipSync::probeNpc)
    ts.mouth.probe(LipSync::subjectProbe);
  }

void MdlVisual::stopDlgAnim(Npc& npc, bool atEase) {
  if(faceState) {
    faceState->cues.stop();
    faceState->voiceBrows.stop();
    faceState->voiceFace.stop(npc.world().tickCount());
    faceState->voiceNow = nullptr;
    }
  atEase = atEase && Gaze::holdsGestureHead();
  if(talkState) {
    talkState->mouth.stop();
    talkState->gestures.stop();
    talkState->gestureSeq = nullptr;
    if(!atEase)
      talkState->gestureHead = npc.world().tickCount();  // the head goes with what the body does next
    }
  const uint16_t count = 11;
  for(uint16_t i=0; i<count; i++)
    skInst->stopAnim(gestureName(uint16_t(i+1)).data(),atEase);

  if(npc.processPolicy()<=NpcProcessPolicy::AiNormal) {
    // avoid PCI traffic on distant npc's
    startFaceAnim(npc,"VISEME",1,0);
    }
  }
