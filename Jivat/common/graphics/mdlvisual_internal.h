#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include "mdlvisual.h"
#include "graphics/bodywetness.h"
#include "graphics/hair/hairrenderer.h"
#include "graphics/mesh/eyeblink.h"
#include "graphics/mesh/eyes.h"
#include "graphics/mesh/facerig.h"
#include "graphics/mesh/gaze.h"
#include "graphics/mesh/listenface.h"
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/speechbrows.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/xsoma_pose.h"

struct MdlVisual::WetBody final {
  BodyWetness::State state;
  uint64_t           tick = 0; // of the last step: it dries by the time that passed, however rarely it is updated
  };

struct MdlVisual::QuiverState final {
  struct Ground {
    bool           valid = false;
    Tempest::Vec3  at, bottom;
    Quiver::Ground plane;
    };
  Quiver quiv;
  Ground ground;
  float  stepUs = 0;
  float  cpuUs = 0, rayUs = 0, clear = 0;
  int    rays = 0;
  bool   near = false;
  float  hand = 0;
  };

struct MdlVisual::TalkState final {
  LipSync                    mouth;
  TalkGestures               gestures;
  const Animation::Sequence* gestureSeq = nullptr;
  uint64_t                   gestureHead = 0;
  uint32_t                   gestureSyl = 0;
  EyeBlink                   blink;
  uint32_t                   blinkShift = 0;
  uint32_t                   listenNodsSeen = 0;
  };

struct MdlVisual::FaceState final {
  FaceRig                           face;
  Eyes                              eyes;
  Gaze::Source                      lookSource = Gaze::Source::None;
  Tempest::Vec3                     lookAt;
  SpeechCues                        cues;
  SpeechCues::Out                   cueStarts;
  SpeechBrows                       voiceBrows;
  SpeechFace                        voiceFace;
  size_t                            accentsLogged = 0;
  std::shared_ptr<LipSync::Track>   voiceNow;
  uint64_t                          voiceAt = 0;
  bool                              voiceOwnBrows = false;
  SpeechBrows                       heardBrows;
  std::optional<FaceProfile::Brows> heardRule;
  ListenFace                        listenFace;
  TalkGestures::Mood                lineMood = TalkGestures::Mood::Neutral;
  uint64_t                          lineMoodUntil = 0;
  TalkGestures::Mood                heardMood = TalkGestures::Mood::Neutral;
  uint32_t                          cueCount = 0;
  float                             faceUploadUs = 0;
  };

struct MdlVisual::GroomRigState final {
  MeshAttach                      groom;
  Attach<HairRenderer::Item>      hairV2;
  RenderRig::Gait                 rigGait, rigGaitNow;
  std::vector<Tempest::Matrix4x4> rigPalette;
  std::vector<Tempest::Matrix4x4> hybridLegacyBaseTr;
  Tempest::Matrix4x4              hybridLegacyBasePos = Tempest::Matrix4x4::mkIdentity();
  std::unique_ptr<XsomaPose>      xsomaPose;
  uint64_t                        xsomaTickCount = 0;
  bool                            rigPaletteValid = false;
  bool                            hybridOverlayActive = false;
  bool                            hasCachedLeanInput = false;
  Lean::Input                     cachedLeanInput{};
  const Animation::Sequence*      lastXsomaBaseSeq = nullptr;
  uint64_t                        lastXsomaBaseOrigin = 0;
  };

struct MdlVisual::AuxVisualState final {
  AuxVisualState();
  AuxVisualState(const AuxVisualState&) = delete;
  AuxVisualState& operator=(const AuxVisualState&) = delete;
  ~AuxVisualState();

  struct PfxSlot {
    Effect   view;
    uint64_t timeUntil = 0;
    int      id = 0;
    bool     noSlot = false;
    bool     untilStop = false;
    };

  struct TorchSlot {
    std::unique_ptr<ObjVisual> view;
    size_t                     boneId = size_t(-1);
    };

  struct ArrowPin {
    ItemView           view; // with the arrow's effect while it fades (graphics/itemview)
    std::string        visual;
    size_t             bone = size_t(-1);
    Tempest::Matrix4x4 local;
    };

  LazyItemAttach                  ammunition, stateItm;
  std::vector<ItemAttach>         item;
  std::vector<ArrowPin>           stuckArrows;
  std::vector<PfxSlot>            effects;
  std::string_view                muted;
  std::unique_ptr<Effect>         pfx;
  TorchSlot                       torch;
  std::string                     hnpcVisualName;
  std::unique_ptr<Effect>         hnpcVisual;
  std::vector<Tempest::Matrix4x4> renderedPose;
  std::vector<uint8_t>            renderedMask;
  };

namespace MdlVisualInternal {

bool inverseBasis(const Tempest::Matrix4x4& m, double inverse[3][3]);
bool validRenderFrame(const Tempest::Matrix4x4& m);
// Strip non-uniform lateral body scale (Gothic II B_SetNpcVisual 1.1/0.9 X scale) and shear from a head bone
// frame while preserving exact volume (isotropic cbrt(|det|)), orientation, and translation.
Tempest::Matrix4x4 uniformHeadFrame(const Tempest::Matrix4x4& m);
// thinking of an answer: the point aside and up of the one it talks to (TalkGestures::eyesAside), turned around
// `head` by yaw (+ to the left as Gaze turns) and pitch, radians
Tempest::Vec3 asidePoint(const Tempest::Vec3& head, const Tempest::Vec3& target, float yaw, float pitch);

constexpr float EyeAsideHead = 0.3f;  // a head with eyes of its own: of the look aside the head takes this part
constexpr float EyesUp       = 11.f;  // cm: the eyes of a head of the original above its bone, along its up (x)

}

template<class View>
inline void MdlVisual::bind(Attach<View>& slot, std::string_view bone) {
  slot.boneId = skeleton==nullptr ? size_t(-1) : skeleton->findNode(bone);
  slot.bone   = bone;
  // sync?
  }

template<class View>
inline void MdlVisual::rebindAttaches(Attach<View>& mesh, const Skeleton& to) {
  if(mesh.bone.empty())
    mesh.boneId = size_t(-1); else
    mesh.boneId = to.findNode(mesh.bone);
  }

template<class View>
inline void MdlVisual::syncAttaches(Attach<View>& att) {
  if(att.view.isEmpty())
    return;
  auto& pose = *skInst;
  auto  p    = pos;
  if(att.boneId<pose.boneCount())
    p = attachMatrix(att.boneId);
  att.view.setObjMatrix(p);
  }
