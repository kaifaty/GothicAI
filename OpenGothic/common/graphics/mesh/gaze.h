#pragma once

#include <Tempest/Matrix4x4>
#include <Tempest/Vec>

#include <cstddef>
#include <cstdint>
#include <memory>

class Skeleton;

// Gaze: a character looks at whom it talks to. Runs as a post-pass over the world-space bone
// matrices that Pose builds (after FootIk): the head turns first, the chest and the waist join for
// larger angles; the turn is smooth and limited, a partner behind the back is let go.
//
// The head as the animation moves it: its turn aside is taken out whole (the head looks at the partner, not
// where the animation turns it), of its bend up and down the slow part (a nod stays), its tilt to a side
// stays. While the hands gesture as it speaks (Input::steady) the head is not the gesture's: the dialog
// gestures swing the trunk with the head on it up to 30 degrees aside, down and to a side at up to 110
// degrees a second, keyed ten times a second - with the turn taken out, the tilt and the quick part of the
// bend were left over, a head rocking on a still gaze. All three are taken out then: the head is held by the
// gaze and moved by the voice (TalkGestures), the trunk and the hands gesture under it
// (reports/content/2026-11-hero-head/gesture-head.md).
class Gaze final {
  public:
    // why it looks there
    enum class Source : uint8_t {
      None,
      Talk,      // the one it talks to
      Script,    // AI_LookAtNpc, AI_LookAt
      Focus,     // the hero: the npc in focus
      Attention, // an npc: the hero coming close, a weapon drawn, a fight (world/objects/attention)
      Input,     // explicit head input relative to the body, for this actor tick
      };

    struct Input final {
      bool          active  = false;
      Tempest::Vec3 target  = {};      // where to look: the eyes of the other one
      Tempest::Vec3 forward = {1,0,0}; // horizontal facing of the body
      bool          headOnly = false;  // the hero (the body is the player's), one walking
      Source        source  = Source::None;
      uint64_t      dt      = 0;
      Tempest::Vec3 talk    = {};      // the head moving with the voice: pitch (+ up), yaw, roll, radians
      bool          eyes    = false;   // an own head with eyes: the face aims at the target from them...
      Tempest::Vec3 eyesAt  = {};      // ...here in the frame of the head bone (else from the bone itself)
      bool          steady  = false;   // its hands gesture as it speaks: the head is not moved by the gesture's animation
      };

    // State for the test bench, degrees
    struct Probe final {
      bool          valid    = false;
      bool          active   = false;
      Source        source   = Source::None;
      float         weight   = 0;
      float         yaw      = 0;  // smoothed turn
      float         pitch    = 0;
      float         yawGoal  = 0;  // where the target is, from the body facing
      float         pitchGoal= 0;
      float         error    = -1; // angle between the facing of the head and the target, -1 if unknown
      float         headYaw  = 0;  // parts of the turn: head, chest, waist
      float         chestYaw = 0;
      float         waistYaw = 0;
      float         animYaw  = 0;  // the head as animated, from the body facing
      float         animPitch= 0;
      float         animRoll = 0;  // its tilt to a side as animated (the turn around where the face looks)
      float         roll     = 0;  // the tilt of the head as shown
      float         steady   = 0;  // how much the head is held against the gesture's animation, 0..1
      float         hipsYaw  = 0;  // the hips as animated, from where the npc faces
      Tempest::Vec3 head     = {};
      Tempest::Vec3 facing   = {};
      Tempest::Vec3 target   = {};
      };

    static bool    isEnabled() { return enabledFlag; }
    static void    setEnabled(bool e);
    // the head of one whose hands gesture is held against the gesture's animation, and a gesture whose voice is over
    // is stopped at ease (OPENGOTHIC_GESTURE_HEAD=0: the head goes with the gesture and the gesture is cut, as before)
    static bool    holdsGestureHead();
    static void    setGestureHead(bool e);

    static bool    isValidFor(const Skeleton* sk);
    static void    probeDefault(const Skeleton* sk, const Tempest::Matrix4x4* tr, size_t numBones,
                                const Tempest::Vec3& forward, Probe& p);

    void           setSkeleton(const Skeleton* sk);
    bool           isValid() const { return rig != nullptr; }
    bool           isActive() const { return rig != nullptr && weight>0.f; }
    bool           isIdle() const { return rig == nullptr || (weight<=0.f && steadyW<=0.f && talk.x==0.f && talk.y==0.f && talk.z==0.f && !tracking); }
    uint32_t       shiftCount() const { return rig != nullptr ? shifts : 0; }  // the eyes went elsewhere: to a partner, away, a jump (a blink comes then)

    // Moves the smoothed state toward the input; true if the pose has to be rebuilt
    bool           update(const Input& in);
    void           clear();
    void           syncFromSkeleton(const Tempest::Matrix4x4* tr, size_t numBones);
    void           apply(Tempest::Matrix4x4* tr, size_t numBones);
    void           probe(Probe& p) const;

    static Probe       playerProbe;   // filled every frame for the hero
    static Probe       subjectProbe;  // and for the npc the test bench watches
    static const void* probeNpc;

  private:
    friend struct SmallRigsContract;
    struct Rig;
    static std::shared_ptr<const Rig> buildRig(const Skeleton* sk);
    static std::shared_ptr<const Rig> cachedRig(const Skeleton* sk);

    static bool                enabledFlag;
    std::shared_ptr<const Rig> rig;
    bool                headOnly = false;
    Source              source   = Source::None;
    bool                tracking = false; // looked at the target the last update
    uint32_t            shifts   = 0;
    float               lastGoal = 0;     // yawGoal of the last update

    float               weight  = 0;
    float               yaw     = 0;  // radians, smoothed
    float               pitch   = 0;
    float               yawGoal = 0;
    float               pitchGoal = 0;
    Tempest::Vec3       target  = {};
    Tempest::Vec3       forward = {1,0,0};  // of the body, the turns are counted from it
    Tempest::Vec3       npcForward = {};    // where the npc faces

    // from the last pose
    Tempest::Vec3       hips    = {};       // facing of the hips as animated (at a mob it may differ from the npc)
    Tempest::Vec3       headPos = {};
    bool                eyes     = false;   // aims from the eyes (Input::eyes)...
    Tempest::Vec3       eyesAt   = {};      // ...in the frame of the head bone
    Tempest::Vec3       eyesPos  = {};      // where they were drawn by the last pose, world
    bool                eyesKnown = false;
    int                 faceAxis = -1;  // local axis of the head bone that points where the face does
    float               faceSign = 1;
    float               steadyW  = 0;   // the head held against the gesture's animation, 0..1
    float               animRoll = 0;   // the tilt of the head as animated
    float               roll     = 0;   // debug: and as shown
    float               animYaw  = 0;   // the head as animated, from the body facing
    float               animPitch = 0;
    float               animPitchLp = 0; // its slow part
    float               parts[3] = {};  // debug: head, chest, waist turn, radians
    float               error    = -1;
    Tempest::Vec3       facing   = {};
    Tempest::Vec3       talk     = {};
  };
