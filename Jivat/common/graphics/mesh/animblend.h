#pragma once

#include <Tempest/Vec>
#include "asset/modeltypes.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <type_traits>
#include <vector>

#include "animation.h"

class SaveArchive;

// Transitions between animations by inertialization (D. Bollo, "Inertialization: High-Performance
// Animation Transitions in Gears of War", GDC 2018). When a bone switches to another animation, the
// new one plays at once; the difference to the pose the bone was shown in, and to its velocity, is an
// offset that fades to zero over the blend time on a quintic curve. The curve ends with zero velocity
// and acceleration and does not overshoot zero. Where the two poses match, nothing changes.
//
// Beyond Bollo: the velocity is kept across the offset too and away from zero (a bit), not dropped,
// so a limb that moves fast at a switch does not jerk; all bones that switch in one frame share one
// blend time, so a leg stays a leg on the way.
//
// Replaces the cross-fade of Pose: it started from a frozen pose (the body stopped for the first
// frames of every switch) and did nothing where the new animation has no blend time (most T_
// transitions): the legs jumped up to a meter in a frame when a run stopped. Switched off, that
// cross-fade comes back, to compare.
class AnimBlend final {
  public:
    using Sample = asset::AnimationSample;

    // Tuned on the bench (anim, quad-zoo): longer or with more swing out, the feet of a creature that
    // stops from a gallop stay in the air too long
    struct Params final {
      float minTime   = 0.15f;  // seconds: a switch blends at least this long (MDS gives 0 for most T_)
      float scale     = 1.f;    // of the MDS blend times
      float maxTime   = 0.3f;
      // a large offset takes longer: its fastest turn (1.875 * angle / time on the quintic) is not
      // faster than this, rad/s; the same for a move, cm/s. All bones switching together share the
      // longest time
      float turnSpeed = 12.f;
      float moveSpeed = 400.f;
      // an offset that grows at the switch (the new animation moves away fast: a landing, the next
      // hit of a combo) keeps growing for a moment, up to this * offset / blend time: the curve
      // then goes out up to ~11% further (27% at 2). Bollo drops that velocity: the limbs jerked
      float outSpeed  = 1.f;
      // the velocity across the offset (Bollo drops it too) swings the bone aside and back, up to
      // this * offset / blend time: aside up to ~20% of the offset
      float sideSpeed = 1.f;
      // a switch into a blow (an animation with an optimal frame) of a body that holds a weapon is not
      // longer, s: the MDS starts a blow at once, and its arc decides the hit. t_1hAttackR starts wound up
      // behind the left shoulder and crosses the front by its third frame; blended the usual 0.3 s from
      // the stance, it crossed with the arm still pulled to the stance, a palm short of the body
      float blowTime  = 0.08f;
      // an animation stopped at ease (easeOut: the hands of one whose voice is over come to rest): its bones go
      // back as fast at most as the MDS's blend out, a linear fade, would turn them. The quintic curve is 1.875
      // times as fast at its middle as a linear fade of the same length, so it takes this many times as long;
      // maxTime does not cut it (that limit is for legs: these bones carry no weight), easeMax does
      float easeScale = 1.875f;
      float easeMax   = 1.f;
      };

    // For the test bench
    struct Probe final {
      bool     valid   = false;
      uint32_t active  = 0;   // bones blending
      uint32_t started = 0;   // switches since the last probe
      float    angle   = 0;   // the largest rotation offset now, degrees
      float    time    = 0;   // the longest blend time started since the last probe, seconds
      };

    static bool    isEnabled();
    static void    setEnabled(bool e);
    static bool    setParam(std::string_view name, float v);
    static const Params& params();

    AnimBlend() = default;
    ~AnimBlend() = default;
    AnimBlend(const AnimBlend&) = default;
    AnimBlend& operator=(const AnimBlend&) = default;
    AnimBlend(AnimBlend&&) noexcept = default;
    AnimBlend& operator=(AnimBlend&&) noexcept = default;

    void           reset(size_t numBones);
    void           clear() noexcept;
    void           clearSampleReferences() noexcept;
    size_t         boneCount() const noexcept { return slab.count; }
    size_t         slabBytes() const noexcept { return slab.byteSize(); }
    size_t         offsetCapacity() const noexcept { return off.capacity(); }
    bool           hasOffsetsAllocated() const noexcept { return off.capacity() > 0; }
    void           setLog(bool l) { log = l; }  // switches to the log (the hero, JIVAT_ANIBLEND_LOG=1)
    // the body holds a weapon (its skeleton has the slot): its blows switch in blowTime at most
    void           setWeaponBody(bool w) { weaponBody = w; }
    // This animation is being stopped at ease: the bones that switch from it at the next apply blend over
    // easeScale times its blend out (Params), apart from the other switches of that frame
    void           easeOut(const Animation::Sequence* seq) { easeSeq = seq; steadySeq = nullptr; }

    bool           isSteadySingleLayer(const Animation::Sequence* seq, uint64_t sAnim, uint64_t now) const {
      const bool extDone = !externalDriven ||
                           (!externalClockPending && drivenCount==slab.count && externalWeight(now)<=0.f);
      return steadySeq!=nullptr && steadySeq==seq && steadyOrigin==sAnim &&
             !dirtyDrivers && activeOffsets==0 && external.empty() && extDone &&
             easeSeq==nullptr && now>=outTime;
      }
    void           markSteadySingleLayer(const Animation::Sequence* seq, uint64_t sAnim, uint64_t now=0) {
      const bool extDone = !externalDriven ||
                           (!externalClockPending && drivenCount==slab.count && now>0 && externalWeight(now)<=0.f);
      if(seq!=nullptr && !dirtyDrivers && activeOffsets==0 && external.empty() && extDone && easeSeq==nullptr) {
        steadySeq    = seq;
        steadyOrigin = sAnim;
        } else {
        steadySeq    = nullptr;
        }
      }
    void           clearSteadySingleLayer() { steadySeq = nullptr; }
    void           rebindSequence(const Animation::Sequence* from, const Animation::Sequence* to) noexcept {
      if(from == nullptr || from == to)
        return;
      for(size_t i=0; i<slab.count; ++i) {
        if(slab.cur[i].seq == from)
          slab.cur[i].seq = to;
        if(slab.drv[i].seq == from)
          slab.drv[i].seq = to;
        }
      if(steadySeq == from)
        steadySeq = to;
      if(easeSeq == from)
        easeSeq = to;
      }

    static constexpr uint64_t UseSeqBlend = std::numeric_limits<uint64_t>::max();

    // What drives a bone this frame: the animation and when it started (a switch is a change of
    // either), and the key frames around the time, a then b (the velocity of the animation). smooth: the
    // animation is sampled on the curve through its keys (animsample.h), t of the way from a to b, with the
    // keys before a and after b (null where the clip has none): its velocity is the curve's there
    void           drive(size_t bone, const Animation::Sequence& seq, uint64_t sAnim,
                         const Sample& a, const Sample& b, float fpsRate,
                         const Sample* before=nullptr, const Sample* after=nullptr, float t=0, bool smooth=false,
                         uint64_t blendInOverrideMs=UseSeqBlend, uint64_t blendOutOverrideMs=UseSeqBlend) {
      auto& d = slab.cur[bone];
      const auto& p = slab.drv[bone];
      if(d.seq==&seq && d.sAnim==sAnim && p.seq==&seq && p.sAnim==sAnim && !externalDriven)
        return;
      if(d.seq==nullptr) {
        ++drivenCount;
        if(bone<256)
          drivenMask[bone>>6] |= (uint64_t(1)<<(bone&63));
        }
      if(p.seq!=&seq || p.sAnim!=sAnim)
        dirtyDrivers = true;
      steadySeq = nullptr;
      d.seq    = &seq;
      d.sAnim  = sAnim;
      d.in     = (blendInOverrideMs  != UseSeqBlend) ? blendInOverrideMs  : seq.blendIn;
      d.out    = (blendOutOverrideMs != UseSeqBlend) ? blendOutOverrideMs : seq.blendOut;
      d.a      = &a;
      d.b      = &b;
      d.rate   = fpsRate;
      d.before = before;
      d.after  = after;
      d.t      = t;
      d.smooth = smooth;
      }

    // out = what the animations give (raw) with the offsets of the bones that switched; bones nothing
    // ever drove are left as they are. True while something blends
    bool           apply(const Sample* raw, Sample* out, size_t numBones, uint64_t now);
    // An external pose (a settled physical body), without a synthetic animation driver. The next
    // apply starts the same inertial transition for every bone, including bones not keyed by an
    // animation. This is separate from the normal driver's switch detection.
    void           transitionFrom(const Sample* shown, size_t numBones, uint64_t now,
                                  const Sample* previous=nullptr, uint64_t previousTime=0);
    bool           hasExternalSeed() const { return !external.empty(); }
    // Finished local targets after root-motion cancellation and procedural passes, sampled ahead.
    void           setExternalTarget(const Sample* current, const Sample* next, size_t numBones, float rate);
    // The common driverless transition curve, also used for an affine bone's stretch/shear.
    float          externalWeight(uint64_t now) const;
    // Only the driverless external transition; written in the optional ragdoll save entry.
    void           saveExternal(SaveArchive& fout) const;
    void           loadExternal(SaveArchive& fin, size_t expectedBones, bool hasVelocityState=true);
    void           probe(Probe& p);

  private:
    friend struct AnimBlendLazyContract;
    friend class PoseAnimBlendLazyContract;

    struct Driver final {
      const Animation::Sequence* seq   = nullptr;
      uint64_t                   sAnim = 0;
      uint64_t                   in    = 0;
      uint64_t                   out   = 0;
      const Sample*              a     = nullptr;
      const Sample*              b     = nullptr;
      float                      rate  = 0;
      const Sample*              before = nullptr;
      const Sample*              after  = nullptr;
      float                      t      = 0;
      bool                       smooth = false;
      };

    struct PrevDriver final {
      const Animation::Sequence* seq   = nullptr;
      uint64_t                   sAnim = 0;
      uint64_t                   out   = 0;
      };

    struct BlendSlab final {
      static constexpr size_t Align =
        std::max<size_t>({size_t(16), alignof(Driver), alignof(PrevDriver), alignof(Sample)});

      BlendSlab() = default;
      ~BlendSlab();
      BlendSlab(const BlendSlab& other);
      BlendSlab& operator=(const BlendSlab& other);
      BlendSlab(BlendSlab&& other) noexcept;
      BlendSlab& operator=(BlendSlab&& other) noexcept;

      void   clear() noexcept;
      void   reset(size_t newCount);
      size_t byteSize() const noexcept { return bytes; }

      size_t      count    = 0;
      size_t      capacity = 0;
      size_t      bytes    = 0;
      void*       storage  = nullptr;
      Driver*     cur      = nullptr;
      PrevDriver* drv      = nullptr;
      Sample*     last     = nullptr;

    private:
      void allocate(size_t cap);
      };

    // x(t) from x0 with velocity v0 to 0 at t1, zero velocity and acceleration there
    struct Curve final {
      float t1 = 0, x0 = 0, v0 = 0, a0 = 0, A = 0, B = 0, C = 0;
      void  init(float x0, float v0, float t1, float vMax);
      float at(float t) const;
      };

    struct Offset final {
      bool          active = false;
      uint64_t      start  = 0;
      float         end    = 0;
      // rotation (as a rotation vector) and move, each along the offset and across it
      Curve         rot, rotSide, pos, posSide;
      Tempest::Vec3 axis, axisSide, dir, dirSide;
      // switched off: the old cross-fade from the pose shown, frozen, over the new animation's
      // longer blend time
      bool          fade   = false;
      Sample        from;
      float         fadeTime = 0;
      };

    // a bone that switched this frame: its offset and the offset's velocity, turn and move
    struct Switch final {
      size_t        bone  = 0;
      Tempest::Vec3 turn, dturn, move, dmove;
      float         angle = 0, len = 0;
      float         time  = 0;  // from the MDS
      bool          ease  = false;  // out of an animation stopped at ease
      };

    void           ensureOffsets();
    void           prepare(size_t bone, const Sample& target, const Sample& shown, float dtShown, float dtNow);
    void           begin(uint64_t now);

    BlendSlab               slab;   // cur, drv, last
    std::vector<Offset>     off;
    std::vector<Switch>     pend;   // switches of this frame
    std::vector<Sample>     external;
    std::vector<Sample>     externalPrevious;
    uint64_t                externalPreviousTime = 0;
    uint64_t                outTime  = 0;  // when the current out was made
    uint64_t                lastTime = 0;
    uint32_t                started  = 0;
    uint32_t                activeOffsets = 0;
    uint32_t                drivenCount   = 0;
    uint64_t                drivenMask[4] = {};
    const Animation::Sequence* steadySeq  = nullptr;
    uint64_t                steadyOrigin  = 0;
    bool                    dirtyDrivers  = false;
    bool                    log      = false;
    bool                    weaponBody = false;
    const Animation::Sequence* easeSeq = nullptr;  // stopped at ease since the last apply
    float               lastBlend = 0;
    bool                externalDriven = false;
    Curve               externalFade;
    uint64_t            externalStart = 0;
    bool                externalClockPending = false;
  };
