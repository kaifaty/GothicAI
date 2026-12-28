#include "asset/modeltypes.h"
#include "game/serialize.h"
#include "graphics/mesh/aim.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/bowdraw.h"
#include "graphics/mesh/ikmath.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"

#include <Tempest/MemReader>
#include <Tempest/MemWriter>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

static_assert(std::is_copy_constructible_v<BowDraw> && std::is_copy_assignable_v<BowDraw>,
              "BowDraw must preserve copy semantics");
static_assert(std::is_nothrow_move_constructible_v<BowDraw> && std::is_nothrow_move_assignable_v<BowDraw>,
              "BowDraw must preserve nothrow move semantics");
static_assert(std::is_copy_constructible_v<Pose> && std::is_copy_assignable_v<Pose>,
              "Pose must preserve copy semantics");
static_assert(std::is_nothrow_move_constructible_v<Pose> && std::is_nothrow_move_assignable_v<Pose>,
              "Pose must preserve nothrow move semantics");

class BowDrawContract final {
  public:
    static BowDraw makeEagerBaseline(const Skeleton& skel) {
      BowDraw bd;
      bd.setSkeleton(&skel);
      if(bd.hasBodyTree())
        bd.heldRel.resize(bd.rigNodeCount());
      if(bd.hasArmTree() && bd.hasHeadTree())
        bd.ownRel.resize(bd.rigNodeCount());
      return bd;
      }

    static void forceEagerBuffers(BowDraw& bd) {
      if(bd.hasBodyTree() && bd.heldRel.size()<bd.rigNodeCount())
        bd.heldRel.resize(bd.rigNodeCount());
      if(bd.hasArmTree() && bd.hasHeadTree() && bd.ownRel.size()<bd.rigNodeCount())
        bd.ownRel.resize(bd.rigNodeCount());
      }

    static void forceEagerBuffers(Pose& pose) {
      forceEagerBuffers(pose.mutableBowDrawForContract());
      }

    static size_t heldSize(const BowDraw& bd) { return bd.heldRel.size(); }
    static size_t ownSize(const BowDraw& bd) { return bd.ownRel.size(); }
    static size_t heldCap(const BowDraw& bd) { return bd.heldRel.capacity(); }
    static size_t ownCap(const BowDraw& bd) { return bd.ownRel.capacity(); }
    static const Tempest::Matrix4x4* heldPtr(const BowDraw& bd) { return bd.heldRel.data(); }
    static const Tempest::Matrix4x4* ownPtr(const BowDraw& bd) { return bd.ownRel.data(); }
    static size_t nodeCount(const BowDraw& bd) { return bd.rigNodeCount(); }

    static bool valid(const BowDraw& bd) { return bd.isValid(); }
    static bool active(const BowDraw& bd) { return bd.active; }
    static float weight(const BowDraw& bd) { return bd.weight; }
    static bool capture(const BowDraw& bd) { return bd.capture; }
    static bool holding(const BowDraw& bd) { return bd.holding; }
    static bool held(const BowDraw& bd) { return bd.held; }
    static bool ownHeld(const BowDraw& bd) { return bd.ownHeld; }
    static bool ownStarted(const BowDraw& bd) { return bd.ownStarted; }
    static bool leadFrozen(const BowDraw& bd) { return bd.leadFrozen; }
    static const Tempest::Vec3& ownStart(const BowDraw& bd) { return bd.ownStart; }
    static const Tempest::Matrix4x4& lead(const BowDraw& bd) { return bd.lead; }
    static const Tempest::Matrix4x4& clavHeld(const BowDraw& bd) { return bd.clavHeld; }
    static const Tempest::Matrix4x4& quiverOfNeck(const BowDraw& bd) { return bd.quiverOfNeck; }
    static const std::vector<Tempest::Matrix4x4>& heldRel(const BowDraw& bd) { return bd.heldRel; }
    static const std::vector<Tempest::Matrix4x4>& ownRel(const BowDraw& bd) { return bd.ownRel; }
    static bool hasBodyTree(const BowDraw& bd) { return bd.hasBodyTree(); }
    static bool hasArmTree(const BowDraw& bd) { return bd.hasArmTree(); }
    static bool hasHeadTree(const BowDraw& bd) { return bd.hasHeadTree(); }
    static const BowDraw::Probe& rq(const BowDraw& bd) { return bd.rq; }
  };

namespace {

void require(bool condition, const char* message) {
  if(condition)
    return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(EXIT_FAILURE);
  }

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(__clang__) || defined(__GNUC__)
  asm volatile("" : : "g"(&value) : "memory");
#else
  std::atomic_signal_fence(std::memory_order_seq_cst);
  (void)value;
#endif
  }

Tempest::Matrix4x4 at(float x, float y, float z) {
  auto m = Tempest::Matrix4x4::mkIdentity();
  m.translate(x, y, z);
  return m;
  }

asset::Mat4 toAssetMat4(const Tempest::Matrix4x4& m) {
  asset::Mat4 out{};
  const float* d = m.data();
  for(unsigned col = 0; col < 4; ++col)
    out.columns[col] = {d[col * 4 + 0], d[col * 4 + 1], d[col * 4 + 2], d[col * 4 + 3]};
  return out;
  }

bool matricesExact(const Tempest::Matrix4x4& a, const Tempest::Matrix4x4& b) {
  return std::memcmp(a.data(), b.data(), 16 * sizeof(float)) == 0;
  }

bool vecMatricesExact(const std::vector<Tempest::Matrix4x4>& a, const std::vector<Tempest::Matrix4x4>& b) {
  if(a.size() != b.size())
    return false;
  for(size_t i = 0; i < a.size(); ++i) {
    if(!matricesExact(a[i], b[i]))
      return false;
    }
  return true;
  }

bool poseTransformsExact(const Pose& a, const Pose& b) {
  if(a.boneCount() != b.boneCount())
    return false;
  for(size_t i = 0; i < a.boneCount(); ++i) {
    if(!matricesExact(a.bone(i), b.bone(i)))
      return false;
    }
  return true;
  }

// Builds a synthetic compatible human skeleton with core limbs, head/helmet, and
// optional clavicle/spine/arms, padded with extra bones up to totalBones.
Skeleton makeHumanSkeleton(size_t totalBones, std::string_view name, bool withClavicle = true,
                           bool withSpine = true, bool withArms = true) {
  asset::ModelHierarchy src{};
  auto add = [&](const char* boneName, int16_t parent, const Tempest::Matrix4x4& local) -> int16_t {
    asset::ModelHierarchyNode node{};
    node.name         = boneName;
    node.parent_index = parent;
    node.transform    = toAssetMat4(local);
    src.nodes.push_back(std::move(node));
    return int16_t(src.nodes.size() - 1);
    };

  const int16_t root = add("BIP01", -1, at(0.f, 0.f, 0.f));
  if(withSpine) {
    const int16_t pelvis = add("BIP01 PELVIS", root, at(0.f, 95.f, 0.f));
    const int16_t spine  = add("BIP01 SPINE", pelvis, at(0.f, 12.f, 0.f));
    const int16_t spine1 = add("BIP01 SPINE1", spine, at(0.f, 14.f, 0.f));
    const int16_t chest  = add("BIP01 SPINE2", spine1, at(0.f, 16.f, 0.f));
    const int16_t neck   = add("BIP01 NECK", chest, at(0.f, 15.f, 0.f));
    const int16_t head   = add("BIP01 HEAD", neck, at(0.f, 12.f, 0.f));
    add("ZS_HELMET", head, at(0.f, 16.f, 0.f));

    if(withArms) {
      const int16_t rParent = withClavicle ? add("BIP01 R CLAVICLE", neck, at(-6.f, -2.f, 0.f)) : chest;
      const int16_t rUpper  = add("BIP01 R UPPERARM", rParent, at(-14.f, 0.f, 0.f));
      const int16_t rFore   = add("BIP01 R FOREARM", rUpper, at(-25.f, 0.f, 0.f));
      const int16_t rHand   = add("BIP01 R HAND", rFore, at(-23.f, 0.f, 0.f));
      add("BIP01 R FINGER0", rHand, at(-6.f, 0.f, 0.f));
      auto arrowSlot = at(0.f, 2.f, 0.f);
      arrowSlot.rotateOY(180.f); // -X points toward +X (bowHand)
      add("ZS_RIGHTHAND", rHand, arrowSlot);

      const int16_t lClav  = add("BIP01 L CLAVICLE", neck, at(6.f, -2.f, 0.f));
      const int16_t lUpper = add("BIP01 L UPPERARM", lClav, at(14.f, 0.f, 0.f));
      const int16_t lFore  = add("BIP01 L FOREARM", lUpper, at(25.f, 0.f, 0.f));
      const int16_t lHand  = add("BIP01 L HAND", lFore, at(23.f, 0.f, 0.f));
      add("BIP01 L FINGER0", lHand, at(6.f, 0.f, 0.f));
      add("ZS_LEFTHAND", lHand, at(0.f, 1.f, 0.f));
      }

    const int16_t lThigh = add("BIP01 L THIGH", pelvis, at(11.f, -8.f, 0.f));
    const int16_t lCalf  = add("BIP01 L CALF", lThigh, at(0.f, -42.f, 0.f));
    const int16_t lFoot  = add("BIP01 L FOOT", lCalf, at(0.f, -40.f, 0.f));
    add("BIP01 L TOE", lFoot, at(0.f, 0.f, 14.f));

    const int16_t rThigh = add("BIP01 R THIGH", pelvis, at(-11.f, -8.f, 0.f));
    const int16_t rCalf  = add("BIP01 R CALF", rThigh, at(0.f, -42.f, 0.f));
    const int16_t rFoot  = add("BIP01 R FOOT", rCalf, at(0.f, -40.f, 0.f));
    add("BIP01 R TOE", rFoot, at(0.f, 0.f, 14.f));
    } else if(withArms) {
    const int16_t rUpper = add("BIP01 R UPPERARM", root, at(-20.f, 140.f, 0.f));
    const int16_t rFore  = add("BIP01 R FOREARM", rUpper, at(-25.f, 0.f, 0.f));
    const int16_t rHand  = add("BIP01 R HAND", rFore, at(-23.f, 0.f, 0.f));
    auto arrowSlot = at(0.f, 2.f, 0.f);
    arrowSlot.rotateOY(180.f);
    add("ZS_RIGHTHAND", rHand, arrowSlot);

    const int16_t lUpper = add("BIP01 L UPPERARM", root, at(20.f, 140.f, 0.f));
    const int16_t lFore  = add("BIP01 L FOREARM", lUpper, at(25.f, 0.f, 0.f));
    const int16_t lHand  = add("BIP01 L HAND", lFore, at(23.f, 0.f, 0.f));
    add("ZS_LEFTHAND", lHand, at(0.f, 1.f, 0.f));
    }

  const int16_t padParent = int16_t(src.nodes.size() > 4 ? 4 : 0);
  while(src.nodes.size() < totalBones) {
    const std::string extraName = "BIP01_EXTRA_" + std::to_string(src.nodes.size());
    const float off = float(src.nodes.size() % 7) * 0.5f;
    add(extraName.c_str(), padParent, at(off, 1.f, -off));
    }

  src.bbox.min       = {-80.f, 0.f, -30.f};
  src.bbox.max       = {80.f, 190.f, 30.f};
  src.collision_bbox = src.bbox;
  return Skeleton(src, nullptr, name);
  }

Animation::Sequence makeReloadSequence(const Skeleton& skel, bool ownReload) {
  Animation::Sequence seq;
  seq.name       = BowDraw::ReloadAnim;
  seq.layer      = 1;
  seq.animCls    = Animation::Loop;
  seq.ownReload  = ownReload;
  seq.reloadAnim = true;
  seq.data       = std::make_shared<Animation::AnimData>();
  auto& data     = *seq.data;
  data.numFrames = 32;
  data.fpsRate   = 30.f;
  const size_t n = skel.nodes.size();
  data.nodeIndex.reserve(n);
  for(size_t b = 0; b < n; ++b)
    data.nodeIndex.push_back(uint32_t(b));

  const size_t chest = skel.findNode("BIP01 SPINE2");
  const size_t rHand = skel.findNode("BIP01 R HAND");
  const size_t head  = skel.findNode("BIP01 HEAD");

  data.samples.reserve(size_t(data.numFrames) * n);
  for(size_t f = 0; f < data.numFrames; ++f) {
    const float s = float(f) / float(data.numFrames - 1);
    for(size_t b = 0; b < n; ++b) {
      auto local = skel.nodes[b].tr;
      if(b == chest)
        local.rotateOY(12.f * std::sin(s * 3.14159265f));
      if(b == head)
        local.rotateOY(-8.f * s);
      if(b == rHand)
        local.translate(0.f, -3.f * s, -4.f * s);
      asset::AnimationSample sample{};
      const auto q    = IkMath::toQuat(IkMath::transpose(IkMath::rotationOf(local)));
      sample.rotation = {q.w, q.x, q.y, q.z};
      sample.position = {local.at(3, 0), local.at(3, 1), local.at(3, 2)};
      data.samples.push_back(sample);
      }
    }
  data.setupMoveTr();
  return seq;
  }

std::vector<Tempest::Matrix4x4> makeWorldPose(const Skeleton& skel, const Tempest::Matrix4x4& object,
                                              float pelvisYawDeg = 0.f, float chestShiftZ = 0.f) {
  std::vector<Tempest::Matrix4x4> tr = skel.tr;
  const size_t pelvis = skel.findNode("BIP01 PELVIS");
  const size_t chest  = skel.findNode("BIP01 SPINE2");
  for(size_t i = 0; i < tr.size(); ++i) {
    if(pelvisYawDeg != 0.f && i == pelvis)
      tr[i].rotateOY(pelvisYawDeg);
    if(chestShiftZ != 0.f && i == chest)
      tr[i].translate(0.f, 0.f, chestShiftZ);
    tr[i] = object * tr[i];
    }
  return tr;
  }

BowDraw::Input makeDrawInput(uint64_t dtMs = 200, float draw = 0.75f) {
  BowDraw::Input in{};
  in.active     = true;
  in.ready      = true;
  in.draw       = draw;
  in.span       = 40.f;
  in.reload     = -1.f;
  in.arrow      = true;
  in.hasString  = true;
  in.stringRest = {0.f, 0.f, 0.f};
  in.stringPull = {-40.f, 0.f, 0.f};
  in.stringHigh = {0.f, 2.f, 0.f};
  in.bowAxis    = {0.f, 1.f, 0.f};
  in.dt         = dtMs;
  return in;
  }

BowDraw::Input makeReloadInput(float reloadP, bool own, bool ownKnown,
                               const Tempest::Matrix4x4& ownHand0,
                               const Tempest::Matrix4x4& ownHead0,
                               bool withQuiver) {
  BowDraw::Input in{};
  in.active      = true;
  in.ready       = false;
  in.draw        = 0.f;
  in.span        = 40.f;
  in.reload      = reloadP;
  in.reloadTime  = 1.f;
  in.arrow       = true;
  in.hasString   = true;
  in.stringRest  = {0.f, 0.f, 0.f};
  in.stringPull  = {-40.f, 0.f, 0.f};
  in.stringHigh  = {0.f, 2.f, 0.f};
  in.bowAxis     = {0.f, 1.f, 0.f};
  in.grabKnown   = !own;
  in.grabHand    = at(-22.f, -20.f, -15.f);
  in.grabElbow   = at(-18.f, -5.f, -10.f);
  in.own         = own;
  in.ownKnown    = ownKnown;
  in.ownHand0    = ownHand0;
  in.ownHead0    = ownHead0;
  in.quiverKnown = withQuiver;
  in.quiverNow   = at(-20.f, -40.f, -15.f); // mouth below arrow tip -> rq.tipIn <= 0
  in.quiverClip  = at(-18.f, -35.f, -12.f);
  in.dt          = 16;
  return in;
  }

void testIdleAndNonBowPaths() {
  BowDraw empty;
  require(BowDrawContract::heldCap(empty) == 0 && BowDrawContract::ownCap(empty) == 0,
          "default BowDraw must have zero matrix heap capacity");
  require(BowDrawContract::nodeCount(empty) == 0 && !empty.isValid(),
          "default BowDraw must report nodeCount=0 and invalid");

  const Skeleton skel45 = makeHumanSkeleton(45, "BOWDRAW_45.MDS");
  const Skeleton skel65 = makeHumanSkeleton(65, "BOWDRAW_65.MDS");
  const Skeleton skelNoArms = makeHumanSkeleton(20, "BOWDRAW_NOARMS.MDS", false, true, false);
  const Skeleton skelArmsOnly = makeHumanSkeleton(16, "BOWDRAW_ARMSONLY.MDS", false, false, true);
  const Skeleton skelNoClav = makeHumanSkeleton(30, "BOWDRAW_NOCLAV.MDS", false, true, true);

  for(const bool track : {false, true}) {
    BowDraw bd;
    bd.setTrackMetrics(track);
    bd.setSkeleton(&skel45);
    require(bd.isValid(), "compatible 45-bone rig must set valid=true");
    require(BowDrawContract::nodeCount(bd) == skel45.nodes.size(),
            "compatible 45-bone rig must record exact nodeCount");
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "setSkeleton on compatible rig must have zero matrix heap capacity");
    size_t c = 0, h = 0, e = 0;
    require(bd.grabNodes(c, h, e), "compatible rig must expose grabNodes()");
    require(BowDrawContract::hasBodyTree(bd) && BowDrawContract::hasArmTree(bd) &&
              BowDrawContract::hasHeadTree(bd),
            "compatible rig must populate bodyTree, armTree, and headTree");

    const auto obj = at(100.f, 0.f, -50.f);
    auto tr = makeWorldPose(skel45, obj);

    // Idle
    BowDraw::Input idle{};
    idle.dt = 16;
    bd.update(idle);
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "idle update/hold/apply must keep zero matrix heap capacity");
    require(!BowDrawContract::held(bd) && !BowDrawContract::ownHeld(bd),
            "idle path must not set held or ownHeld");

    // Mage / crossbow (active=false)
    BowDraw::Input nonBow = makeDrawInput(16);
    nonBow.active = false;
    nonBow.ready  = false;
    bd.update(nonBow);
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "mage/crossbow inactive path must keep zero matrix heap capacity");

    // Bow raise without ready (active=true, ready=false)
    BowDraw::Input raise = makeDrawInput(16);
    raise.ready = false;
    bd.update(raise);
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "bow-raise without ready must keep zero matrix heap capacity");

    // Through Pose::updateBowDraw + Pose::update
    Pose pose;
    pose.setSkeleton(&skel65);
    pose.setObjectMatrix(obj, true);
    pose.setBowDrawTrackMetrics(track);
    require(pose.isBowDrawValid() && !pose.hasArcheryIkAllocated(),
            "Pose bound to 65-bone rig must have valid BowDraw without allocating ArcheryIkState");
    require(BowDrawContract::heldCap(pose.bowDrawIk()) == 0 && BowDrawContract::ownCap(pose.bowDrawIk()) == 0,
            "Pose::setSkeleton must keep zero BowDraw matrix heap capacity");
    pose.updateBowDraw(idle);
    pose.update(1000, true);
    require(!pose.hasArcheryIkAllocated(),
            "Pose::updateBowDraw/update on idle must keep ArcheryIkState unallocated");
    pose.updateBowDraw(nonBow);
    pose.update(1016, true);
    require(!pose.hasArcheryIkAllocated(),
            "Pose::updateBowDraw/update on non-bow must keep ArcheryIkState unallocated");
    pose.updateBowDraw(raise);
    pose.update(1032, true);
    require(BowDrawContract::heldCap(pose.bowDrawIk()) == 0 && BowDrawContract::ownCap(pose.bowDrawIk()) == 0,
            "Pose::updateBowDraw/update on idle/non-bow/raise must allocate zero BowDraw matrices");
    }

  // Incompatible and partial skeletons
  {
    size_t c = 0, h = 0, e = 0;
    BowDraw bd;
    bd.setSkeleton(nullptr);
    require(!bd.isValid() && BowDrawContract::nodeCount(bd) == 0 &&
              BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0 &&
              !bd.grabNodes(c, h, e),
            "null skeleton must leave valid=false, nodeCount=0, and zero matrix capacity");

    bd.setSkeleton(&skelNoArms);
    require(!bd.isValid() && BowDrawContract::nodeCount(bd) == 0 &&
              BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "skeleton missing arms must leave valid=false, nodeCount=0, and zero matrix capacity");

    bd.setSkeleton(&skelArmsOnly);
    require(bd.isValid() && !bd.grabNodes(c, h, e) && BowDrawContract::nodeCount(bd) == 0 &&
              BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "arms-only skeleton must remain valid=true, grabNodes=false, and zero matrix capacity");
    const auto obj = at(0.f, 0.f, 0.f);
    auto tr = makeWorldPose(skelArmsOnly, obj);
    bd.update(makeDrawInput(200));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "arms-only skeleton without bodyTree must never allocate heldRel or ownRel");

    bd.setSkeleton(&skelNoClav);
    require(bd.isValid() && bd.grabNodes(c, h, e) && !BowDrawContract::hasArmTree(bd) &&
              BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "skeleton without clavicle under neck must populate bodyTree but leave armTree empty and zero heap");
    tr = makeWorldPose(skelNoClav, obj);
    bd.update(makeDrawInput(200));
    bd.hold(tr.data(), tr.size(), obj);
    require(BowDrawContract::heldSize(bd) == skelNoClav.nodes.size() && BowDrawContract::ownCap(bd) == 0,
            "capture on no-clavicle rig must allocate heldRel only");
    bd.update(makeReloadInput(0.20f, true, false, Tempest::Matrix4x4::mkIdentity(),
                              Tempest::Matrix4x4::mkIdentity(), true));
    bd.hold(tr.data(), tr.size(), obj);
    require(BowDrawContract::ownCap(bd) == 0 && !BowDrawContract::ownHeld(bd),
            "reload on no-clavicle rig must keep ownRel unallocated");
    }
  }

void testFirstUseAndRepeatedShots() {
  const Skeleton skel = makeHumanSkeleton(45, "BOWDRAW_REPEAT.MDS");
  const size_t N = skel.nodes.size();
  const size_t chest = skel.findNode("BIP01 SPINE2");
  const size_t neck  = skel.findNode("BIP01 NECK");
  const size_t hand  = skel.findNode("BIP01 R HAND");
  const size_t head  = skel.findNode("BIP01 HEAD");

  Tempest::Matrix4x4 neckInv = skel.tr[neck];
  neckInv.inverse();
  const Tempest::Matrix4x4 ownHand0 = neckInv * skel.tr[hand];
  const Tempest::Matrix4x4 ownHead0 = neckInv * skel.tr[head];

  const auto obj = at(250.f, 10.f, -120.f);

  // Part A: Ordinary reload cycles (heldRel allocates once, ownRel stays capacity == 0)
  {
    BowDraw bd;
    bd.setSkeleton(&skel);
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "initial compatible bind must have zero matrix heap capacity");

    auto trDraw = makeWorldPose(skel, obj);
    bd.update(makeDrawInput(200, 0.85f));
    bd.hold(trDraw.data(), trDraw.size(), obj);
    bd.apply(trDraw.data(), trDraw.size());

    require(BowDrawContract::held(bd), "first capture must set held=true");
    require(BowDrawContract::heldSize(bd) == N && BowDrawContract::heldCap(bd) >= N,
            "first hold capture must allocate heldRel to nodeCount");
    require(BowDrawContract::ownCap(bd) == 0,
            "first hold capture must leave ownRel unallocated");

    const auto* heldPtr = BowDrawContract::heldPtr(bd);
    const size_t heldCap = BowDrawContract::heldCap(bd);
    const auto expectedChestLocal = BowDrawContract::heldRel(bd)[chest];

    // Ordinary reload: perturb upper body and verify hold() restores heldRel without allocating ownRel
    auto trReload = makeWorldPose(skel, obj, 15.f, 20.f);
    bd.update(makeReloadInput(0.20f, false, false, ownHand0, ownHead0, false));
    bd.hold(trReload.data(), trReload.size(), obj);
    require(BowDrawContract::holding(bd) && !BowDrawContract::ownHeld(bd),
            "ordinary reload must set holding=true and keep ownHeld=false");
    require(BowDrawContract::ownCap(bd) == 0,
            "ordinary reload must keep ownRel capacity at 0");
    require(BowDrawContract::heldPtr(bd) == heldPtr && BowDrawContract::heldCap(bd) == heldCap,
            "ordinary reload must reuse heldRel without reallocation");
    // Verify bodyTree[chest] was restored to held frame
    const size_t pelvis = skel.findNode("BIP01 PELVIS");
    const auto frameNow = IkMath::compose(IkMath::rotationOf(obj), IkMath::position(trReload[pelvis]));
    require(matricesExact(trReload[chest], frameNow * expectedChestLocal),
            "ordinary reload hold() must restore captured bodyTree transform from heldRel");
    bd.apply(trReload.data(), trReload.size());

    // Multiple subsequent draw -> shot -> ordinary reload cycles
    for(int cycle = 0; cycle < 5; ++cycle) {
      auto trC = makeWorldPose(skel, obj, float(cycle), 0.f);
      bd.update(makeDrawInput(200, 0.8f));
      bd.hold(trC.data(), trC.size(), obj);
      bd.apply(trC.data(), trC.size());
      require(BowDrawContract::heldPtr(bd) == heldPtr && BowDrawContract::heldCap(bd) == heldCap,
              "repeated draw capture must reuse heldRel without realloc");
      require(BowDrawContract::ownCap(bd) == 0,
              "repeated draw capture must keep ownRel unallocated");

      for(const float p : {0.15f, 0.45f, 0.85f}) {
        auto trR = makeWorldPose(skel, obj, 10.f, 15.f);
        bd.update(makeReloadInput(p, false, false, ownHand0, ownHead0, false));
        bd.hold(trR.data(), trR.size(), obj);
        bd.apply(trR.data(), trR.size());
        require(BowDrawContract::heldPtr(bd) == heldPtr && BowDrawContract::heldCap(bd) == heldCap,
                "repeated ordinary reload must keep heldRel pointer and capacity stable");
        require(BowDrawContract::ownCap(bd) == 0,
                "repeated ordinary reload must keep ownRel unallocated");
        }
      }
    }

  // Part B: Own-clip reload cycles (ownRel allocates once on first own-clip reload, then reuses both)
  {
    BowDraw bd;
    bd.setSkeleton(&skel);

    auto trDraw = makeWorldPose(skel, obj);
    bd.update(makeDrawInput(200, 0.85f));
    bd.hold(trDraw.data(), trDraw.size(), obj);
    bd.apply(trDraw.data(), trDraw.size());
    const auto* heldPtr  = BowDrawContract::heldPtr(bd);
    const size_t heldCap = BowDrawContract::heldCap(bd);
    require(BowDrawContract::ownCap(bd) == 0, "before own-clip reload, ownRel capacity must remain 0");

    // Frame 1: reload = 0.15 (< OwnGrab 0.28) with ownKnown=true, quiverKnown=true -> allocates ownRel, latches ownStarted
    auto trR1 = makeWorldPose(skel, obj, 12.f, 10.f);
    bd.update(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
    bd.hold(trR1.data(), trR1.size(), obj);
    require(BowDrawContract::ownHeld(bd), "first own-clip reload must set ownHeld=true");
    require(BowDrawContract::ownSize(bd) == N && BowDrawContract::ownCap(bd) >= N,
            "first own-clip reload must allocate ownRel to nodeCount");
    const auto* ownPtr  = BowDrawContract::ownPtr(bd);
    const size_t ownCap = BowDrawContract::ownCap(bd);
    bd.apply(trR1.data(), trR1.size());
    require(BowDrawContract::ownStarted(bd), "own-clip frame 1 must latch ownStarted=true");
    require(BowDrawContract::rq(bd).own && BowDrawContract::rq(bd).tipIn <= 0.f,
            "own-clip frame 1 must populate rq.own=true and rq.tipIn<=0");

    // Frame 2: reload = 0.50 (>= OwnOut - 0.1 = 0.48) -> latches leadFrozen=true without realloc
    auto trR2 = makeWorldPose(skel, obj, 14.f, 10.f);
    bd.update(makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true));
    bd.hold(trR2.data(), trR2.size(), obj);
    bd.apply(trR2.data(), trR2.size());
    require(BowDrawContract::leadFrozen(bd), "own-clip frame 2 must latch leadFrozen=true");
    require(BowDrawContract::heldPtr(bd) == heldPtr && BowDrawContract::heldCap(bd) == heldCap,
            "own-clip reload must keep heldRel pointer and capacity stable");
    require(BowDrawContract::ownPtr(bd) == ownPtr && BowDrawContract::ownCap(bd) == ownCap,
            "own-clip reload frame 2 must reuse ownRel without reallocation");

    // Repeated draw -> shot -> own-clip reload cycles: zero per-shot alloc/free
    for(int cycle = 0; cycle < 5; ++cycle) {
      auto trC = makeWorldPose(skel, obj, float(cycle), 0.f);
      bd.update(makeDrawInput(200, 0.8f));
      bd.hold(trC.data(), trC.size(), obj);
      bd.apply(trC.data(), trC.size());
      require(BowDrawContract::heldPtr(bd) == heldPtr && BowDrawContract::heldCap(bd) == heldCap &&
                BowDrawContract::ownPtr(bd) == ownPtr && BowDrawContract::ownCap(bd) == ownCap,
              "subsequent draw captures must keep both buffer pointers and capacities stable");

      for(const float p : {0.15f, 0.50f, 0.88f}) {
        auto trR = makeWorldPose(skel, obj, 10.f, 8.f);
        bd.update(makeReloadInput(p, true, true, ownHand0, ownHead0, true));
        bd.hold(trR.data(), trR.size(), obj);
        bd.apply(trR.data(), trR.size());
        require(BowDrawContract::heldPtr(bd) == heldPtr && BowDrawContract::heldCap(bd) == heldCap &&
                  BowDrawContract::ownPtr(bd) == ownPtr && BowDrawContract::ownCap(bd) == ownCap,
                "repeated own-clip reloads must reuse both buffers with zero per-shot alloc/free");
        }
      }
    }
  }

void testRebindAndDirtyStateReset() {
  const Skeleton skelA    = makeHumanSkeleton(45, "BOWDRAW_REBIND_A.MDS");
  const Skeleton skelB    = makeHumanSkeleton(65, "BOWDRAW_REBIND_B.MDS");
  const Skeleton skelBad  = makeHumanSkeleton(20, "BOWDRAW_REBIND_BAD.MDS", false, true, false);
  const auto obj          = at(40.f, 0.f, 90.f);

  auto makeDirty = [&](BowDraw& bd, const Skeleton& sk) {
    bd.setSkeleton(&sk);
    const size_t neck = sk.findNode("BIP01 NECK");
    const size_t hand = sk.findNode("BIP01 R HAND");
    const size_t head = sk.findNode("BIP01 HEAD");
    Tempest::Matrix4x4 neckInv = sk.tr[neck];
    neckInv.inverse();
    const auto ownHand0 = neckInv * sk.tr[hand];
    const auto ownHead0 = neckInv * sk.tr[head];

    auto tr = makeWorldPose(sk, obj);
    bd.update(makeDrawInput(200, 0.9f));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    tr = makeWorldPose(sk, obj, 10.f, 5.f);
    bd.update(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    tr = makeWorldPose(sk, obj, 12.f, 5.f);
    bd.update(makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    tr = makeWorldPose(sk, obj, 14.f, 5.f);
    bd.update(makeReloadInput(0.90f, true, true, ownHand0, ownHead0, true));
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    require(BowDrawContract::heldCap(bd) > 0 && BowDrawContract::ownCap(bd) > 0 &&
              BowDrawContract::held(bd) && BowDrawContract::ownHeld(bd) &&
              BowDrawContract::ownStarted(bd) && BowDrawContract::leadFrozen(bd) &&
              BowDrawContract::active(bd) && BowDrawContract::weight(bd) > 0.f,
            "dirty fixture must have both buffers allocated and all dirty flags set");
    };

  // 1) Dirty -> another compatible skeleton with different nodeCount
  {
    BowDraw bd;
    makeDirty(bd, skelA);

    bd.setSkeleton(&skelB);
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "rebind to compatible skelB must free both matrix buffers");
    require(!BowDrawContract::held(bd) && !BowDrawContract::ownHeld(bd) &&
              !BowDrawContract::ownStarted(bd) && !BowDrawContract::leadFrozen(bd) &&
              !bd.isActive() && BowDrawContract::weight(bd) == 0.f,
            "rebind to compatible skelB must clear all dirty flags and active state");
    require(BowDrawContract::nodeCount(bd) == skelB.nodes.size() && bd.isValid(),
            "rebind to compatible skelB must update nodeCount and valid");

    // Calling reload before any capture on skelB must not leak old transforms or allocate
    auto trPre = makeWorldPose(skelB, obj, 20.f, 18.f);
    const auto trPreCopy = trPre;
    bd.update(makeReloadInput(0.20f, false, false, Tempest::Matrix4x4::mkIdentity(),
                              Tempest::Matrix4x4::mkIdentity(), false));
    require(!BowDrawContract::holding(bd), "reload before capture after rebind must keep holding=false");
    bd.hold(trPre.data(), trPre.size(), obj);
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0,
            "reload before capture after rebind must not allocate buffers");
    require(vecMatricesExact(trPre, trPreCopy),
            "reload before capture after rebind must not leak old heldRel transforms");

    // Subsequent capture on skelB allocates for skelB's nodeCount
    auto trCap = makeWorldPose(skelB, obj);
    bd.update(makeDrawInput(200, 0.8f));
    bd.hold(trCap.data(), trCap.size(), obj);
    bd.apply(trCap.data(), trCap.size());
    require(BowDrawContract::heldSize(bd) == skelB.nodes.size() && BowDrawContract::ownCap(bd) == 0,
            "capture after rebind must allocate heldRel for the new nodeCount");
    }

  // 2) Dirty -> incompatible skeleton
  {
    BowDraw bd;
    makeDirty(bd, skelA);

    bd.setSkeleton(&skelBad);
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0 &&
              !BowDrawContract::valid(bd) && !bd.isValid() && BowDrawContract::nodeCount(bd) == 0 &&
              !BowDrawContract::held(bd) && !BowDrawContract::ownHeld(bd) &&
              !BowDrawContract::ownStarted(bd) && !BowDrawContract::leadFrozen(bd) &&
              !bd.isActive(),
            "rebind to incompatible skeleton must free buffers, reset nodeCount, and clear all dirty flags");
    }

  // 3) Dirty -> nullptr
  {
    BowDraw bd;
    makeDirty(bd, skelB);

    bd.setSkeleton(nullptr);
    require(BowDrawContract::heldCap(bd) == 0 && BowDrawContract::ownCap(bd) == 0 &&
              !BowDrawContract::valid(bd) && !bd.isValid() && BowDrawContract::nodeCount(bd) == 0 &&
              !BowDrawContract::held(bd) && !BowDrawContract::ownHeld(bd) &&
              !BowDrawContract::ownStarted(bd) && !BowDrawContract::leadFrozen(bd) &&
              !bd.isActive(),
            "rebind to nullptr must free buffers, reset nodeCount=0, and clear all dirty flags");
    }
  }

void testCopyAssignAndPoseIntegration() {
  const Skeleton skel = makeHumanSkeleton(45, "BOWDRAW_COPY.MDS");
  const size_t neck   = skel.findNode("BIP01 NECK");
  const size_t hand   = skel.findNode("BIP01 R HAND");
  const size_t head   = skel.findNode("BIP01 HEAD");
  Tempest::Matrix4x4 neckInv = skel.tr[neck];
  neckInv.inverse();
  const auto ownHand0 = neckInv * skel.tr[hand];
  const auto ownHead0 = neckInv * skel.tr[head];
  const auto obj      = at(-180.f, 20.f, 340.f);

  // 1) BowDraw standalone copy ctor & copy assignment across all states + idle -> dirty
  {
    enum class State { Idle, PostCapture, MidOrdinaryReload, MidOwnReload };
    for(const State st : {State::Idle, State::PostCapture, State::MidOrdinaryReload, State::MidOwnReload}) {
      BowDraw src;
      src.setSkeleton(&skel);
      if(st != State::Idle) {
        auto tr = makeWorldPose(skel, obj);
        src.update(makeDrawInput(200, 0.8f));
        src.hold(tr.data(), tr.size(), obj);
        src.apply(tr.data(), tr.size());
        }
      if(st == State::MidOrdinaryReload) {
        auto tr = makeWorldPose(skel, obj, 10.f, 6.f);
        src.update(makeReloadInput(0.25f, false, false, ownHand0, ownHead0, false));
        src.hold(tr.data(), tr.size(), obj);
        src.apply(tr.data(), tr.size());
        }
      if(st == State::MidOwnReload) {
        auto tr1 = makeWorldPose(skel, obj, 10.f, 6.f);
        src.update(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
        src.hold(tr1.data(), tr1.size(), obj);
        src.apply(tr1.data(), tr1.size());
        auto tr2 = makeWorldPose(skel, obj, 12.f, 6.f);
        src.update(makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true));
        src.hold(tr2.data(), tr2.size(), obj);
        src.apply(tr2.data(), tr2.size());
        }

      BowDraw copyCtor(src);
      BowDraw copyAssign;
      copyAssign = src;

      if(st == State::Idle) {
        require(BowDrawContract::heldCap(copyCtor) == 0 && BowDrawContract::ownCap(copyCtor) == 0,
                "idle BowDraw copy ctor must stay zero-capacity");
        require(BowDrawContract::heldCap(copyAssign) == 0 && BowDrawContract::ownCap(copyAssign) == 0,
                "idle BowDraw copy assign must stay zero-capacity");
        }
      if(st != State::Idle) {
        require(BowDrawContract::heldPtr(copyCtor) != BowDrawContract::heldPtr(src) &&
                  BowDrawContract::heldPtr(copyAssign) != BowDrawContract::heldPtr(src),
                "non-empty heldRel copy must own independent heap buffer");
        }
      if(st == State::MidOwnReload) {
        require(BowDrawContract::ownPtr(copyCtor) != BowDrawContract::ownPtr(src) &&
                  BowDrawContract::ownPtr(copyAssign) != BowDrawContract::ownPtr(src),
                "non-empty ownRel copy must own independent heap buffer");
        } else {
        require(BowDrawContract::ownCap(copyCtor) == 0 && BowDrawContract::ownCap(copyAssign) == 0,
                "empty ownRel copy must retain zero capacity");
        }

      // Advance src, copyCtor, copyAssign identically and assert bit-for-bit transform parity
      const auto nextIn = (st == State::MidOwnReload)
                              ? makeReloadInput(0.68f, true, true, ownHand0, ownHead0, true)
                              : (st == State::MidOrdinaryReload)
                                    ? makeReloadInput(0.55f, false, false, ownHand0, ownHead0, false)
                                    : makeDrawInput(16, 0.55f);
      auto trSrc  = makeWorldPose(skel, obj, 5.f, 3.f);
      auto trCtor = trSrc;
      auto trAssg = trSrc;
      src.update(nextIn);
      copyCtor.update(nextIn);
      copyAssign.update(nextIn);
      src.hold(trSrc.data(), trSrc.size(), obj);
      copyCtor.hold(trCtor.data(), trCtor.size(), obj);
      copyAssign.hold(trAssg.data(), trAssg.size(), obj);
      src.apply(trSrc.data(), trSrc.size());
      copyCtor.apply(trCtor.data(), trCtor.size());
      copyAssign.apply(trAssg.data(), trAssg.size());
      require(vecMatricesExact(trCtor, trSrc) && vecMatricesExact(trAssg, trSrc),
              "copied BowDraw must match source transforms bit-for-bit");
      }

    // Idle source assigned into dirty destination
    BowDraw idleSrc;
    idleSrc.setSkeleton(&skel);

    BowDraw dirtyDst;
    dirtyDst.setSkeleton(&skel);
    {
      auto tr = makeWorldPose(skel, obj);
      dirtyDst.update(makeDrawInput(200, 0.9f));
      dirtyDst.hold(tr.data(), tr.size(), obj);
      dirtyDst.apply(tr.data(), tr.size());
      auto tr1 = makeWorldPose(skel, obj, 10.f, 5.f);
      dirtyDst.update(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
      dirtyDst.hold(tr1.data(), tr1.size(), obj);
      dirtyDst.apply(tr1.data(), tr1.size());
      auto tr2 = makeWorldPose(skel, obj, 12.f, 5.f);
      dirtyDst.update(makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true));
      dirtyDst.hold(tr2.data(), tr2.size(), obj);
      dirtyDst.apply(tr2.data(), tr2.size());
    }

    dirtyDst = idleSrc;
    require(BowDrawContract::heldSize(dirtyDst) == 0 && BowDrawContract::ownSize(dirtyDst) == 0 &&
              !BowDrawContract::held(dirtyDst) && !BowDrawContract::ownHeld(dirtyDst) &&
              !BowDrawContract::ownStarted(dirtyDst) && !BowDrawContract::leadFrozen(dirtyDst),
            "assigning idle BowDraw into dirty destination must clear buffers and dirty flags");
    auto trClean = makeWorldPose(skel, obj);
    auto trFresh = trClean;
    BowDraw fresh;
    fresh.setSkeleton(&skel);
    dirtyDst.update(makeDrawInput(200, 0.8f));
    fresh.update(makeDrawInput(200, 0.8f));
    dirtyDst.hold(trClean.data(), trClean.size(), obj);
    fresh.hold(trFresh.data(), trFresh.size(), obj);
    dirtyDst.apply(trClean.data(), trClean.size());
    fresh.apply(trFresh.data(), trFresh.size());
    require(vecMatricesExact(trClean, trFresh),
            "dirty BowDraw overwritten by idle BowDraw must cleanly re-capture on next draw");
    }

  // 2) Pose copy ctor / copy assignment across states + Pose::save()/load() + Aim/Mage/CBow parity
  {
    AnimationSolver solver;
    solver.setSkeleton(&skel);
    const Animation::Sequence reloadSeq = makeReloadSequence(skel, true);

    enum class PoseState { Idle, PostCapture, MidOrdinaryReload, MidOwnReload };
    for(const PoseState st : {PoseState::Idle, PoseState::PostCapture,
                              PoseState::MidOrdinaryReload, PoseState::MidOwnReload}) {
      Pose src;
      src.setSkeleton(&skel);
      src.setObjectMatrix(obj, true);
      src.update(1000, true);
      if(st == PoseState::MidOwnReload) {
        require(src.startAnim(solver, &reloadSeq, 0, BS_NONE, Pose::Force, 1000),
                "own-reload sequence must start on Pose");
        src.update(1000, true);
        }

      if(st != PoseState::Idle) {
        src.updateBowDraw(makeDrawInput(200, 0.8f));
        src.update(1016, true);
        }
      if(st == PoseState::MidOrdinaryReload) {
        src.updateBowDraw(makeReloadInput(0.25f, false, false, ownHand0, ownHead0, false));
        src.update(1032, true);
        }
      if(st == PoseState::MidOwnReload) {
        src.updateBowDraw(makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true));
        src.update(1032, true);
        src.updateBowDraw(makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true));
        src.update(1048, true);
        }

      Pose copyCtor(src);
      Pose copyAssign;
      copyAssign = src;

      if(st == PoseState::Idle) {
        require(BowDrawContract::heldCap(copyCtor.bowDrawIk()) == 0 &&
                  BowDrawContract::ownCap(copyCtor.bowDrawIk()) == 0,
                "idle Pose copy ctor must keep BowDraw buffers empty");
        }
      if(st != PoseState::Idle) {
        require(BowDrawContract::heldPtr(copyCtor.bowDrawIk()) != BowDrawContract::heldPtr(src.bowDrawIk()) &&
                  BowDrawContract::heldPtr(copyAssign.bowDrawIk()) != BowDrawContract::heldPtr(src.bowDrawIk()),
                "copied Pose must hold independent BowDraw heldRel buffer");
        }
      if(st == PoseState::MidOwnReload) {
        require(BowDrawContract::ownPtr(copyCtor.bowDrawIk()) != BowDrawContract::ownPtr(src.bowDrawIk()) &&
                  BowDrawContract::ownPtr(copyAssign.bowDrawIk()) != BowDrawContract::ownPtr(src.bowDrawIk()),
                "copied Pose mid own-reload must hold independent BowDraw ownRel buffer");
        }

      const auto nextIn = (st == PoseState::MidOwnReload)
                              ? makeReloadInput(0.66f, true, true, ownHand0, ownHead0, true)
                              : (st == PoseState::MidOrdinaryReload)
                                    ? makeReloadInput(0.60f, false, false, ownHand0, ownHead0, false)
                                    : makeDrawInput(16, 0.5f);
      src.updateBowDraw(nextIn);
      copyCtor.updateBowDraw(nextIn);
      copyAssign.updateBowDraw(nextIn);
      src.update(1064, true);
      copyCtor.update(1064, true);
      copyAssign.update(1064, true);
      require(poseTransformsExact(copyCtor, src) && poseTransformsExact(copyAssign, src),
              "copied Pose must match source transforms bit-for-bit across subsequent frames");
      }

    // Pose::save() / Pose::load() round-trip & binary format invariance
    Pose lazyPose, eagerPose;
    lazyPose.setSkeleton(&skel);
    eagerPose.setSkeleton(&skel);
    BowDrawContract::forceEagerBuffers(eagerPose);
    lazyPose.setObjectMatrix(obj, true);
    eagerPose.setObjectMatrix(obj, true);
    lazyPose.setHeadRotation(7.f, -11.f);
    eagerPose.setHeadRotation(7.f, -11.f);
    lazyPose.update(2000, true);
    eagerPose.update(2000, true);

    std::vector<uint8_t> lazyBytes, eagerBytes;
    {
      Tempest::MemWriter w(lazyBytes);
      Serialize out(w);
      out.setEntry("pose");
      lazyPose.save(out);
    }
    {
      Tempest::MemWriter w(eagerBytes);
      Serialize out(w);
      out.setEntry("pose");
      eagerPose.save(out);
    }
    require(lazyBytes == eagerBytes, "Pose::save() bytes must be identical regardless of BowDraw buffer allocation");

    Pose loaded;
    loaded.setSkeleton(&skel);
    loaded.setObjectMatrix(obj, true);
    {
      Tempest::MemReader r(lazyBytes);
      Serialize in(r);
      require(in.setEntry("pose"), "saved pose entry must exist");
      loaded.load(in, solver);
    }
    require(poseTransformsExact(loaded, lazyPose),
            "Pose::load() round-trip must preserve transforms bit-for-bit");
    require(BowDrawContract::heldCap(loaded.bowDrawIk()) == 0 &&
              BowDrawContract::ownCap(loaded.bowDrawIk()) == 0,
            "loaded Pose without bow draw must keep zero BowDraw matrix heap capacity");

    // Aim / Mage / Crossbow parity against eager baseline
    const size_t lSlot = skel.findNode("ZS_LEFTHAND");
    for(const bool isCrossbow : {false, true}) {
      Pose lazyAim, eagerAim;
      lazyAim.setSkeleton(&skel);
      eagerAim.setSkeleton(&skel);
      BowDrawContract::forceEagerBuffers(eagerAim);
      lazyAim.setObjectMatrix(obj, true);
      eagerAim.setObjectMatrix(obj, true);
      lazyAim.update(3000, true);
      eagerAim.update(3000, true);

      Aim::Input aimIn{};
      aimIn.active  = true;
      aimIn.arrow   = isCrossbow;
      aimIn.dir     = {0.8f, 0.25f, 0.55f};
      aimIn.forward = {0.f, 0.f, 1.f};
      aimIn.lean    = 0.15f;
      aimIn.side    = 0.08f;
      aimIn.slot    = isCrossbow ? lSlot : size_t(-1);
      aimIn.dt      = 100;

      BowDraw::Input inactiveBow{};
      inactiveBow.active = false;
      inactiveBow.ready  = false;
      inactiveBow.dt     = 100;

      for(int f = 0; f < 6; ++f) {
        lazyAim.updateBowDraw(inactiveBow);
        eagerAim.updateBowDraw(inactiveBow);
        lazyAim.updateAim(aimIn);
        eagerAim.updateAim(aimIn);
        lazyAim.update(uint64_t(3000) + uint64_t(f + 1) * 16u, true);
        eagerAim.update(uint64_t(3000) + uint64_t(f + 1) * 16u, true);
        require(poseTransformsExact(lazyAim, eagerAim),
                isCrossbow ? "crossbow Aim transforms must match eager baseline bit-for-bit"
                           : "mage Aim transforms must match eager baseline bit-for-bit");
        require(BowDrawContract::heldCap(lazyAim.bowDrawIk()) == 0 &&
                  BowDrawContract::ownCap(lazyAim.bowDrawIk()) == 0,
                "mage/crossbow Aim must keep BowDraw matrix heap capacity at 0");
        }
      }
    }
  }

struct Stats final {
  double p50Ns = 0.0;
  double p95Ns = 0.0;
  };

Stats computeStats(std::vector<double> samples) {
  std::sort(samples.begin(), samples.end());
  const size_t n = samples.size();
  Stats s{};
  if(n == 0)
    return s;
  s.p50Ns = (n % 2 == 1) ? samples[n / 2] : 0.5 * (samples[n / 2 - 1] + samples[n / 2]);
  const size_t idx95 = std::min(n - 1, size_t(double(n - 1) * 0.95));
  s.p95Ns = samples[idx95];
  return s;
  }

template <class Fn>
double measureBatchNs(size_t batch, Fn&& fn) {
  using Clock = std::chrono::steady_clock;
  const auto t0 = Clock::now();
  for(size_t i = 0; i < batch; ++i)
    fn(i);
  std::atomic_signal_fence(std::memory_order_seq_cst);
  const auto t1 = Clock::now();
  return std::chrono::duration<double, std::nano>(t1 - t0).count() / double(batch);
  }

void runPairedBenchmarkForRig(const Skeleton& skel, const char* label) {
  const size_t N = skel.nodes.size();
  const size_t matBytes = sizeof(Tempest::Matrix4x4);

  // 1) Matrix heap capacity comparison at idle, capture, ordinary reload, own-clip reload
  const auto obj = at(120.f, 0.f, -80.f);
  const size_t neck = skel.findNode("BIP01 NECK");
  const size_t hand = skel.findNode("BIP01 R HAND");
  const size_t head = skel.findNode("BIP01 HEAD");
  Tempest::Matrix4x4 neckInv = skel.tr[neck];
  neckInv.inverse();
  const auto ownHand0 = neckInv * skel.tr[hand];
  const auto ownHead0 = neckInv * skel.tr[head];

  const auto measureCap = [](const BowDraw& bd) -> size_t {
    return BowDrawContract::heldCap(bd) + BowDrawContract::ownCap(bd);
    };

  BowDraw before = BowDrawContract::makeEagerBaseline(skel);
  BowDraw after;
  after.setSkeleton(&skel);

  const size_t beforeIdleCap = measureCap(before);
  const size_t afterIdleCap  = measureCap(after);
  require(beforeIdleCap == 2 * N && afterIdleCap == 0,
          "paired capacity check: eager idle must be 2*N and lazy idle must be 0");

  auto trBefore = makeWorldPose(skel, obj);
  auto trAfter  = trBefore;
  const auto drawIn = makeDrawInput(200, 0.8f);
  before.update(drawIn);
  after.update(drawIn);
  before.hold(trBefore.data(), trBefore.size(), obj);
  after.hold(trAfter.data(), trAfter.size(), obj);
  before.apply(trBefore.data(), trBefore.size());
  after.apply(trAfter.data(), trAfter.size());
  require(vecMatricesExact(trAfter, trBefore), "benchmark capture parity mismatch");

  const size_t beforeCapCap = measureCap(before);
  const size_t afterCapCap  = measureCap(after);
  require(afterCapCap == N && BowDrawContract::ownCap(after) == 0,
          "paired capacity check: lazy post-capture must be N (heldRel only)");

  trBefore = makeWorldPose(skel, obj, 10.f, 5.f);
  trAfter  = trBefore;
  const auto ordIn = makeReloadInput(0.25f, false, false, ownHand0, ownHead0, false);
  before.update(ordIn);
  after.update(ordIn);
  before.hold(trBefore.data(), trBefore.size(), obj);
  after.hold(trAfter.data(), trAfter.size(), obj);
  before.apply(trBefore.data(), trBefore.size());
  after.apply(trAfter.data(), trAfter.size());
  require(vecMatricesExact(trAfter, trBefore), "benchmark ordinary reload parity mismatch");

  const size_t beforeOrdCap = measureCap(before);
  const size_t afterOrdCap  = measureCap(after);
  require(afterOrdCap == N && BowDrawContract::ownCap(after) == 0,
          "paired capacity check: lazy ordinary reload must remain N");

  trBefore = makeWorldPose(skel, obj, 12.f, 5.f);
  trAfter  = trBefore;
  const auto ownIn = makeReloadInput(0.15f, true, true, ownHand0, ownHead0, true);
  before.update(ownIn);
  after.update(ownIn);
  before.hold(trBefore.data(), trBefore.size(), obj);
  after.hold(trAfter.data(), trAfter.size(), obj);
  before.apply(trBefore.data(), trBefore.size());
  after.apply(trAfter.data(), trAfter.size());
  require(vecMatricesExact(trAfter, trBefore), "benchmark own-clip reload parity mismatch");

  const size_t beforeOwnCap = measureCap(before);
  const size_t afterOwnCap  = measureCap(after);
  require(afterOwnCap == 2 * N && beforeOwnCap == 2 * N,
          "paired capacity check: both eager and lazy reach 2*N on own-clip reload");

  std::printf("[bench %s N=%zu] BowDraw matrix heap capacity (matrices / bytes, NOT sizeof(Pose)):\n"
              "  idle           : before=%3zu (%5zu B)  after=%3zu (%5zu B)\n"
              "  after_capture  : before=%3zu (%5zu B)  after=%3zu (%5zu B)\n"
              "  ordinary_reload: before=%3zu (%5zu B)  after=%3zu (%5zu B)\n"
              "  own_clip_reload: before=%3zu (%5zu B)  after=%3zu (%5zu B)\n",
              label, N,
              beforeIdleCap, beforeIdleCap * matBytes, afterIdleCap, afterIdleCap * matBytes,
              beforeCapCap,  beforeCapCap  * matBytes, afterCapCap,  afterCapCap  * matBytes,
              beforeOrdCap,  beforeOrdCap  * matBytes, afterOrdCap,  afterOrdCap  * matBytes,
              beforeOwnCap,  beforeOwnCap  * matBytes, afterOwnCap,  afterOwnCap  * matBytes);

  // 2) Interleaved A/B batched latency measurements (median p50 & p95)
  constexpr size_t rounds     = 25;
  constexpr size_t bindBatch  = 256;
  constexpr size_t firstBatch = 128;
  constexpr size_t repBatch   = 64;
  constexpr size_t repCycles  = 8;

  const auto basePose = makeWorldPose(skel, obj);
  const auto relPose  = makeWorldPose(skel, obj, 10.f, 5.f);
  const auto ownIn2   = makeReloadInput(0.50f, true, true, ownHand0, ownHead0, true);

  std::vector<double> bindBefore(rounds), bindAfter(rounds);
  std::vector<double> capBefore(rounds), capAfter(rounds);
  std::vector<double> ordBefore(rounds), ordAfter(rounds);
  std::vector<double> ownBefore(rounds), ownAfter(rounds);
  std::vector<double> repBefore(rounds), repAfter(rounds);

  auto runBind = [&](bool eager) {
    return measureBatchNs(bindBatch, [&](size_t) {
      BowDraw bd = eager ? BowDrawContract::makeEagerBaseline(skel) : BowDraw();
      if(!eager)
        bd.setSkeleton(&skel);
      const size_t cap = BowDrawContract::heldCap(bd) + BowDrawContract::ownCap(bd);
      doNotOptimize(cap);
      });
    };

  auto runFirstCapture = [&](bool eager) {
    std::vector<BowDraw> items(firstBatch);
    for(size_t i = 0; i < firstBatch; ++i)
      items[i] = eager ? BowDrawContract::makeEagerBaseline(skel) : BowDraw();
    if(!eager) {
      for(size_t i = 0; i < firstBatch; ++i)
        items[i].setSkeleton(&skel);
      }
    std::vector<Tempest::Matrix4x4> tr = basePose;
    return measureBatchNs(firstBatch, [&](size_t i) {
      tr = basePose;
      items[i].update(drawIn);
      items[i].hold(tr.data(), tr.size(), obj);
      items[i].apply(tr.data(), tr.size());
      doNotOptimize(tr[hand]);
      });
    };

  auto runFirstOrdinaryReload = [&](bool eager) {
    std::vector<BowDraw> items(firstBatch);
    std::vector<Tempest::Matrix4x4> tr = basePose;
    for(size_t i = 0; i < firstBatch; ++i) {
      items[i] = eager ? BowDrawContract::makeEagerBaseline(skel) : BowDraw();
      if(!eager)
        items[i].setSkeleton(&skel);
      tr = basePose;
      items[i].update(drawIn);
      items[i].hold(tr.data(), tr.size(), obj);
      items[i].apply(tr.data(), tr.size());
      }
    return measureBatchNs(firstBatch, [&](size_t i) {
      tr = relPose;
      items[i].update(ordIn);
      items[i].hold(tr.data(), tr.size(), obj);
      items[i].apply(tr.data(), tr.size());
      doNotOptimize(tr[hand]);
      });
    };

  auto runFirstOwnReload = [&](bool eager) {
    std::vector<BowDraw> items(firstBatch);
    std::vector<Tempest::Matrix4x4> tr = basePose;
    for(size_t i = 0; i < firstBatch; ++i) {
      items[i] = eager ? BowDrawContract::makeEagerBaseline(skel) : BowDraw();
      if(!eager)
        items[i].setSkeleton(&skel);
      tr = basePose;
      items[i].update(drawIn);
      items[i].hold(tr.data(), tr.size(), obj);
      items[i].apply(tr.data(), tr.size());
      }
    return measureBatchNs(firstBatch, [&](size_t i) {
      tr = relPose;
      items[i].update(ownIn);
      items[i].hold(tr.data(), tr.size(), obj);
      items[i].apply(tr.data(), tr.size());
      doNotOptimize(tr[hand]);
      });
    };

  auto runRepeated = [&](bool eager) {
    BowDraw bd = eager ? BowDrawContract::makeEagerBaseline(skel) : BowDraw();
    if(!eager)
      bd.setSkeleton(&skel);
    std::vector<Tempest::Matrix4x4> tr = basePose;
    // Warm past first allocation so this measures steady-state repeated shots/reloads
    bd.update(drawIn);
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());
    tr = relPose;
    bd.update(ownIn);
    bd.hold(tr.data(), tr.size(), obj);
    bd.apply(tr.data(), tr.size());

    return measureBatchNs(repBatch, [&](size_t) {
      for(size_t c = 0; c < repCycles; ++c) {
        tr = basePose;
        bd.update(drawIn);
        bd.hold(tr.data(), tr.size(), obj);
        bd.apply(tr.data(), tr.size());
        tr = relPose;
        bd.update(ownIn);
        bd.hold(tr.data(), tr.size(), obj);
        bd.apply(tr.data(), tr.size());
        tr = relPose;
        bd.update(ownIn2);
        bd.hold(tr.data(), tr.size(), obj);
        bd.apply(tr.data(), tr.size());
        }
      doNotOptimize(tr[hand]);
      });
    };

  // Warm-up
  doNotOptimize(runBind(false));
  doNotOptimize(runBind(true));

  for(size_t r = 0; r < rounds; ++r) {
    const bool afterFirst = (r % 2 == 0);
    if(afterFirst) {
      bindAfter[r] = runBind(false);
      bindBefore[r] = runBind(true);
      capAfter[r] = runFirstCapture(false);
      capBefore[r] = runFirstCapture(true);
      ordAfter[r] = runFirstOrdinaryReload(false);
      ordBefore[r] = runFirstOrdinaryReload(true);
      ownAfter[r] = runFirstOwnReload(false);
      ownBefore[r] = runFirstOwnReload(true);
      repAfter[r] = runRepeated(false);
      repBefore[r] = runRepeated(true);
      } else {
      bindBefore[r] = runBind(true);
      bindAfter[r] = runBind(false);
      capBefore[r] = runFirstCapture(true);
      capAfter[r] = runFirstCapture(false);
      ordBefore[r] = runFirstOrdinaryReload(true);
      ordAfter[r] = runFirstOrdinaryReload(false);
      ownBefore[r] = runFirstOwnReload(true);
      ownAfter[r] = runFirstOwnReload(false);
      repBefore[r] = runRepeated(true);
      repAfter[r] = runRepeated(false);
      }
    }

  const auto printRow = [&](const char* op, const std::vector<double>& b, const std::vector<double>& a) {
    const Stats sb = computeStats(b);
    const Stats sa = computeStats(a);
    std::printf("  %-24s before p50=%8.1f ns (p95=%8.1f ns) | after p50=%8.1f ns (p95=%8.1f ns)\n",
                op, sb.p50Ns, sb.p95Ns, sa.p50Ns, sa.p95Ns);
    };
  std::printf("[bench %s N=%zu] Batched paired latency (%zu interleaved rounds):\n", label, N, rounds);
  printRow("setSkeleton_bind", bindBefore, bindAfter);
  printRow("first_draw_capture", capBefore, capAfter);
  printRow("first_ordinary_reload", ordBefore, ordAfter);
  printRow("first_own_clip_reload", ownBefore, ownAfter);
  printRow("repeated_8x_draw_reload", repBefore, repAfter);
  }

void testPairedBenchmark() {
  const Skeleton skel45 = makeHumanSkeleton(45, "BOWDRAW_BENCH_45.MDS");
  const Skeleton skel65 = makeHumanSkeleton(65, "BOWDRAW_BENCH_65.MDS");
  runPairedBenchmarkForRig(skel45, "rig45");
  runPairedBenchmarkForRig(skel65, "rig65");
  std::printf("Scope note: metrics apply strictly to BowDraw matrix heap capacity and isolated BowDraw "
              "bind/hold/apply microbenchmarks on synthetic compatible rigs; do not extrapolate to full-game "
              "FPS or total engine RSS.\n");
  }

} // namespace

int main() {
  testIdleAndNonBowPaths();
  testFirstUseAndRepeatedShots();
  testRebindAndDirtyStateReset();
  testCopyAssignAndPoseIntegration();
  testPairedBenchmark();
  std::printf("BowDraw contracts passed\n");
  return EXIT_SUCCESS;
  }
